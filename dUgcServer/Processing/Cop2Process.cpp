#include "Cop2Process.h"
#include "DluProcess.h"
#include "UgcThrottle.h"
#include <chrono>
#include <stdexcept>
#include <thread>
#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#endif

namespace {
	using namespace std::chrono_literals;
	using Clock = std::chrono::steady_clock;

	void Check(Clock::time_point deadline) {
		if (UgcThrottle::IsCancelled()) throw UgcThrottle::Cancelled{};
		if (Clock::now() >= deadline) throw std::runtime_error("COP2 timeout");
	}

#ifdef _WIN32
	struct Handle {
		HANDLE value;
		~Handle() { if (value) CloseHandle(value); }
	};

	double Seconds(FILETIME value) {
		return (static_cast<uint64_t>(value.dwHighDateTime) << 32 | value.dwLowDateTime) * 1e-7;
	}
#else
	struct Child {
		pid_t pid;
		~Child() {
			if (pid <= 0) return;
			kill(pid, SIGKILL);
			while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
		}
	};
#endif
}

void Cop2Process::Run(const std::filesystem::path& executable, const std::vector<std::string>& args, const Budget& budget) {
	if (!executable.is_absolute() || !std::filesystem::is_regular_file(executable))
		throw std::runtime_error("Configure cop2_path to an installed COP2 executable");
	const auto deadline = Clock::now() + std::chrono::seconds(budget.timeoutSeconds);
	Check(deadline);
#ifdef _WIN32
	auto cmd = Process::QuoteWindowsArgument(executable.wstring());
	for (const auto& arg : args) cmd += L" " + Process::QuoteWindowsArgument(std::filesystem::path(arg).wstring());
	Handle group{ CreateJobObjectW(nullptr, nullptr) };
	JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
	limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
	if (budget.memoryBytes) {
		limits.ProcessMemoryLimit = budget.memoryBytes;
		limits.BasicLimitInformation.LimitFlags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
	}
	if (!group.value || !SetInformationJobObject(group.value, JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
		throw std::runtime_error("Cannot create COP2 job");
	if (budget.cpuPercent) {
		JOBOBJECT_CPU_RATE_CONTROL_INFORMATION cpu{};
		cpu.ControlFlags = JOB_OBJECT_CPU_RATE_CONTROL_ENABLE | JOB_OBJECT_CPU_RATE_CONTROL_HARD_CAP;
		cpu.CpuRate = std::min(budget.cpuPercent, 100u) * 100;
		if (!SetInformationJobObject(group.value, JobObjectCpuRateControlInformation, &cpu, sizeof(cpu)))
			throw std::runtime_error("Cannot set COP2 CPU budget");
	}
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	PROCESS_INFORMATION info{};
	if (!CreateProcessW(executable.c_str(), cmd.data(), nullptr, nullptr, FALSE,
		CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS | CREATE_SUSPENDED, nullptr, nullptr, &startup, &info))
		throw std::runtime_error("Cannot launch COP2");
	Handle process{ info.hProcess }, thread{ info.hThread };
	if (!AssignProcessToJobObject(group.value, process.value) || ResumeThread(thread.value) == DWORD(-1)) {
		TerminateProcess(process.value, 1);
		throw std::runtime_error("Cannot start limited COP2 job");
	}
	while (WaitForSingleObject(process.value, 25) == WAIT_TIMEOUT) Check(deadline);
	DWORD code = 1;
	FILETIME created{}, ended{}, kernel{}, user{};
	if (GetProcessTimes(process.value, &created, &ended, &kernel, &user))
		UgcThrottle::Charge(Seconds(kernel) + Seconds(user));
	if (!GetExitCodeProcess(process.value, &code) || code != 0)
		throw std::runtime_error("COP2 exit " + std::to_string(code));
#else
	std::vector<char*> argv{ const_cast<char*>(executable.c_str()) };
	for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
	argv.push_back(nullptr);
	const auto parent = getpid();
	const auto pid = fork();
	if (pid < 0) throw std::runtime_error("Cannot fork COP2");
	if (!pid) {
#ifdef __linux__
		if (prctl(PR_SET_PDEATHSIG, SIGKILL) < 0 || getppid() != parent) _exit(126);
#endif
		if (budget.memoryBytes) {
			rlimit limit{ budget.memoryBytes, budget.memoryBytes };
			if (setrlimit(RLIMIT_AS, &limit)) _exit(126);
		}
		const auto fd = open("/dev/null", O_RDWR);
		if (fd < 0 || dup2(fd, 0)<0 || dup2(fd, 1)<0 || dup2(fd, 2)<0) _exit(126);
		Process::CloseInheritedFds(3);
		execv(executable.c_str(), argv.data());
		_exit(127);
	}
	Child child{ pid };
	int status = 0;
	rusage usage{};
	double charged = 0;
	clockid_t clock{};
	const bool meter = clock_getcpuclockid(pid, &clock) == 0;
	for (;;) {
		const auto result = wait4(pid, &status, WNOHANG, &usage);
		if (result == pid) {
			child.pid = -1;
			break;
		}
		if (result < 0 && errno != EINTR) {
			if (errno == ECHILD) child.pid = -1;
			throw std::runtime_error("Cannot wait for COP2");
		}
		Check(deadline);
		timespec value{};
		if (meter && clock_gettime(clock, &value) == 0) {
			const double seconds = value.tv_sec + value.tv_nsec * 1e-9;
			UgcThrottle::Charge(seconds - charged);
			charged = seconds;
			UgcThrottle::Checkpoint([pid](bool pause) { kill(pid, pause ? SIGSTOP : SIGCONT); });
		}
		std::this_thread::sleep_for(20ms);
	}
	const auto seconds = [](timeval t) { return t.tv_sec + t.tv_usec * 1e-6; };
	UgcThrottle::Charge(std::max(0.0, seconds(usage.ru_utime) + seconds(usage.ru_stime) - charged));
	if (!WIFEXITED(status)) throw std::runtime_error("COP2 terminated");
	if (WEXITSTATUS(status)) throw std::runtime_error("COP2 exit " + std::to_string(WEXITSTATUS(status)));
#endif
}

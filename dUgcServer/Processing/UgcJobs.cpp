#include "UgcJobs.h"
#include "UgcFormats.h"
#include "UgcBricks.h"
#include "UgcIconPose.h"
#include "UgcSource.h"
#include "ZCompression.h"
#include "json.hpp"
#include "tinyxml2.h"
#include <random>
#include <sstream>
#include <fstream>
#include <cmath>
#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace UgcJobs {
	void AddDownload(UgcStorage::Files& files, const std::string& name, const std::string& data) {
		files[name + ".gz"] = ZCompression::Gzip(data);
		files[name + ".checksum"] = UgcFormats::ChecksumXml(data);
		// Without 3D services the client downloads it as sd0 (after asking its world for the checksum)
		auto sd0 = Sd0::Compress(data);
		if (!sd0.empty()) files[name + ".sd0"] = std::move(sd0);
	}

	std::string LxfmlFromBlob(const std::string& blob) {
		return UgcSource::Xml(blob);
	}

	size_t CountParts(std::string_view xml) {
		const auto count = [xml](std::string_view tag) {
			size_t total = 0;
			for (auto at = xml.find(tag); at != xml.npos; at = xml.find(tag, at + tag.size())) {
				const auto next = at + tag.size();
				if (next < xml.size() && std::string_view(" \t\r\n/>").find(xml[next]) != xml.npos) ++total;
			}
			return total;
		};
		return std::max(count("<Part"), count("<Brick"));
	}

	uint64_t EstimateMemory(size_t parts, const Settings&) {
		return (64ULL << 20) + parts * 4ULL * 40 * 1024;
	}

	std::optional<std::string> WithIconTime(const std::string& stats, double iconMs, double& change) {
		auto parsed = nlohmann::json::parse(stats, nullptr, false);
		if (!parsed.is_object()) return std::nullopt;
		auto& ms = parsed["ms"];
		if (!ms.is_object()) ms = nlohmann::json::object();
		const double before = ms.value("icon", 0.0);
		change = iconMs - before;
		ms["icon"] = std::lround(iconMs);
		ms["total"] = std::max(0L, std::lround(ms.value("total", 0.0) + change));
		return parsed.dump();
	}
}

namespace {
	namespace fs = std::filesystem;
	using Json = nlohmann::json;
	using namespace UgcJobs;

	// Every run owns one unique directory, including preview requests and failures.
	struct Scratch {
		fs::path dir;
		Scratch() {
			std::random_device random;
			auto root = fs::temp_directory_path();
			for (int i = 0; i < 16; ++i) {
				dir = root / ("cop2-" + std::to_string(random()) + "-" + std::to_string(random()));
#ifdef _WIN32
				if (fs::create_directory(dir)) return;
#else
				if (mkdir(dir.c_str(), 0700) == 0) return;
#endif
			}
			throw std::runtime_error("Cannot create COP2 work folder");
		}
		~Scratch() {
			std::error_code ignored;
			fs::remove_all(dir, ignored);
		}
		void Write(const char* name, const std::string& data) const {
			std::ofstream out;
			out.exceptions(std::ios::failbit | std::ios::badbit);
			out.open(dir / name, std::ios::binary);
			out.write(data.data(), data.size());
			out.close();
		}
		std::string Load(const char* name, std::string_view prefix) const {
			auto data = UgcBricks::ReadFile(dir / name);
			if (!data || !data->starts_with(prefix)) throw std::runtime_error(std::string("Bad COP2 output: ") + name);
			return std::move(*data);
		}
	};

	std::string Config(const Settings& s, const UgcIconParams::Values& overrides, uint64_t seed, bool assembly) {
		std::ostringstream out;
		out.imbue(std::locale::classic());
		out << "backend=\"" << s.backend << "\"\nthreads=" << s.threads << "\nsamples=" << (assembly ? 1 : s.samples)
			<< "\nresolution=" << (assembly ? 16 : 128) << "\nseed=" << (seed & INT64_MAX) << "\n";
		if (s.maxRays) out << "max_rays=" << s.maxRays << '\n';
		auto values = s.defaults;
		for (auto& [name, value] : overrides) values[name] = value;
		if (values.empty()) return out.str() + "framing=1.12\n";
		auto p = s.icon;
		UgcIconParams::Apply(p, values);
		const auto turn = glm::transpose(glm::mat3(UgcIconPose::ModelRotation(p.modelYawDegrees, p.modelPitchDegrees, p.modelRollDegrees)));
		const auto eye = UgcIconPose::CameraDirection(p.yawDegrees, p.pitchDegrees);
		const auto forward = turn * -eye;
		const auto up = turn * glm::normalize(glm::vec3(0,1,0) - eye * eye.y);
		const auto sun = turn * UgcIconPose::CameraDirection(p.sunYawDegrees, p.sunPitchDegrees);
		const auto xyz = [&](glm::vec3 v) { out << v.x << ',' << v.y << ',' << v.z; };
		out << "camera=[";
		xyz(forward);
		out << ',';
		xyz(up);
		out << ',' << 18.0f / std::tan(glm::radians(p.fovDegrees) * .5f) << "]\n";
		out << "framing=" << std::max(p.margin, 1.f) << "\n[icon]\nzoom=" << 1.f / std::min(p.margin, 1.f)
			<< "\nshift_x=" << p.offsetX << "\nshift_y=" << p.offsetY << "\nsun_direction=[";
		xyz(sun);
		out << "]\nsun_strength=" << p.sunStrength / 2.5f << "\nambient=" << p.ambient
			<< "\nfill=" << p.fill << "\nspecular=" << p.specular * 5.f << "\nroughness=" << std::sqrt(2.f/(2.f+p.shininess))
			<< "\nexposure=" << p.exposure << "\ncontrast=" << p.contrast << "\nshadows=" << p.shadows
			<< "\nocclusion=" << p.ao.strength << "\n";
		return out.str();
	}

	Outcome Execute(const Settings& settings, const std::string& data, const ModularInput* modules,
		const UgcIconParams::Values& values, uint64_t seed, bool redraw, bool assembly = false) {
		Outcome result;
		try {
			Scratch scratch;
			auto path = [&](const char* name) { return (scratch.dir / name).string(); };
			std::vector<std::string> args;
			if (modules) {
				std::string lots;
				for (auto lot : modules->lots) {
					if (!lots.empty()) lots += '+';
					lots += "1:" + std::to_string(lot);
				}
				args = { "render", "--modules", lots, "--output", path("icon.dds") };
				if (assembly) args.insert(args.end(), { "--assembly", path("assembly.nif") });
			} else if (redraw) {
				scratch.Write("model.nif", data);
				args = { "render", path("model.nif"), "--output", path("icon.dds") };
			} else {
				const auto xml = LxfmlFromBlob(data);
				if (xml.empty()) throw std::runtime_error("Cannot decode UGC LXFML");
				const auto parts = CountParts(xml);
				if (!parts) {
					tinyxml2::XMLDocument doc;
					if (doc.Parse(xml.data(), xml.size()) == tinyxml2::XML_SUCCESS) {
						auto* root = doc.FirstChildElement("LXFML");
						if (root && (root->FirstChildElement("Bricks") || root->FirstChildElement("Scene"))) {
							result.empty = true;
							return result;
						}
					}
				}
				if (settings.maxBricks && parts > settings.maxBricks) throw std::runtime_error("Model exceeds max_model_bricks");
				scratch.Write("model.lxfml", xml);
				args = { "build", path("model.lxfml"), "--optimize", "--icon-from-nif", "--unlit", path("before.nif"), "--output", path("model.nif"), "--icon", path("icon.dds") };
				if (settings.quadrupeds) args.insert(args.end(), { "--type", "automatic", "--embed-pet-idle" });
				if (settings.quadrupeds && settings.bendPetKnees) args.push_back("--bend-pet-knees");
				if (settings.superEmissive) args.push_back("--super-emissive");
			}
			scratch.Write("job.toml", Config(settings, values, seed, assembly));
			args.insert(args.end(), { "--client", settings.client.string(), "--config", path("job.toml"),
				"--report", path("report.json"), "--preview", path("icon.png") });
			Cop2Process::Run(settings.executable, args, settings.budget);
			const auto report = Json::parse(scratch.Load("report.json", "{"));
			if (report.at("schema") != 1) throw std::runtime_error("Unsupported COP2 report");
			const auto dds = scratch.Load("icon.dds", "DDS ");
			if (!assembly && dds.size() != 16512) throw std::runtime_error("Invalid UGC icon size");
			if (assembly) {
				result.files["assembly.nif"] = scratch.Load("assembly.nif", "Gamebryo");
			} else {
				result.files["icon.png"] = scratch.Load("icon.png", "\x89PNG\r\n\x1a\n");
				AddDownload(result.files, "icon.dds", dds);
				if (modules) {
					result.files["combo.json"] = Json{ {"key", modules->key}, {"buildType", modules->buildType} }.dump();
				} else if (!redraw) {
					AddDownload(result.files, "model.nif", scratch.Load("model.nif", "Gamebryo"));
					result.files["model.noao.nif.gz"] = ZCompression::Gzip(scratch.Load("before.nif", "Gamebryo"));
					Json stats = report;
					stats["settings"]["palette"] = "COP2";
					stats["settings"]["colorVariation"] = report.at("variation");
					stats["settings"]["ao"] = report.at("settings").at("bake");
					for (size_t i = 0; i < stats.at("lods").size(); ++i) {
						auto& lod = stats["lods"][i];
						lod["lod"] = i;
						lod["near"] = report.at("ranges").at(i);
						lod["far"] = report.at("ranges").at(i + 1);
						lod["vertices"] = report.at("processed").at(i).at("vertices");
						lod["shapes"] = report.at("shapes").at(i);
						const auto transparent = lod.at("transparentTriangles").get<uint32_t>();
						lod["transparent"] = transparent;
						lod["opaqueBefore"] = lod.at("triangles").get<uint32_t>() - transparent;
						lod["opaqueAfter"] = report.at("processed").at(i).at("triangles").get<uint32_t>() - transparent;
					}
					const auto& ms = report.at("stageMs");
					stats["ms"] = { {"build",ms.value("assemble",0.)}, {"hiddenSurfaces",ms.value("hsr",0.)},
						{"ambientOcclusion",ms.value("lighting",0.)}, {"icon",ms.value("image",0.)}, {"total",report.value("elapsedMs",0.)} };
					result.options = "cop2 " + settings.backend;
					if (settings.quadrupeds && report.value("modelType", "") == "quadruped-pet") {
						if (settings.bendPetKnees) result.options += " bent-knees";
						result.options += " quadruped-pet";
					}
					result.stats = stats.dump();
					result.files["stats.json"] = result.stats;
					result.aoBaked = true;
				}
			}
			result.ok = true;
		} catch (const std::exception& e) {
			result.files.clear();
			result.error = e.what();
		}
		return result;
	}
}

namespace UgcJobs {
	Outcome ProcessModel(const std::string& blob, const Settings& settings, uint64_t seed, const UgcIconParams::Values& values) {
		return Execute(settings, blob, nullptr, values, seed, false);
	}
	Outcome ProcessModular(const ModularInput& input, const Settings& settings, bool assembly) {
		return Execute(settings, {}, &input, input.iconValues, 0, false, assembly);
	}
	Outcome Redraw(const std::string& nif, const Settings& settings, const UgcIconParams::Values& values, uint64_t seed) {
		return Execute(settings, nif, nullptr, values, seed, true);
	}
}

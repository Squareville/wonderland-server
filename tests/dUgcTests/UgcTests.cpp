#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#include <glm/gtc/matrix_transform.hpp>

#include "Game.h"
#include "NifFile.h"
#include "UgcBricks.h"
#include "UgcFormats.h"
#include "UgcJobs.h"
#include "IUgc.h"
#include "UgcIconParams.h"
#include "UgcIconPose.h"
#include "UgcKeys.h"
#include "UgcRender.h"
#include "UgcStorage.h"
#include "UgcThrottle.h"
#include "UgcSource.h"
#include "ZCompression.h"
#include "json.hpp"
#include "../TestTempDir.h"

class Logger;
class dConfig;
namespace Game {
	Logger* logger = nullptr;
	dConfig* config = nullptr;
}


	std::filesystem::path TempFolder(const std::string& name) {
		// One folder per call, test and process: ctest runs the tests in parallel processes
		return TestTempDir::Scratch("ugc_" + name);
	}

TEST(UgcCompression, GzipRoundTrip) {
	const std::string data(10000, 'x');
	const auto gz = ZCompression::Gzip(data);
	ASSERT_GE(gz.size(), 2u);
	EXPECT_EQ(static_cast<uint8_t>(gz[0]), 0x1f);
	EXPECT_EQ(static_cast<uint8_t>(gz[1]), 0x8b);
	EXPECT_EQ(ZCompression::Gunzip(gz), data);
	EXPECT_FALSE(ZCompression::Gunzip("not gzip"));
}

TEST(UgcBricks, ParsesMaterials) {
	const auto materials = UgcBricks::ParseMaterials(R"(<Materials><Material MatID="21" Red="222" Green="0" Blue="13" Alpha="255"/><Material MatID="40" Red="238" Green="238" Blue="238" Alpha="150" MaterialType="shinySteel"/></Materials>)");
	ASSERT_EQ(materials.size(), 2u);
	EXPECT_EQ(materials.at(21).r, 222);
	EXPECT_EQ(materials.at(21).type, "");
	EXPECT_EQ(materials.at(40).type, "shinySteel");
	EXPECT_FALSE(materials.at(21).Transparent());
	EXPECT_TRUE(materials.at(40).Transparent());
}

TEST(UgcBricks, ReadsStoredZipEntries) {
	// A zip with one stored file, "Materials.xml"
	const std::string name = "Materials.xml", content = "<Materials/>";
	std::string zip;
	const auto u16 = [&zip](uint16_t v) { zip.append(reinterpret_cast<const char*>(&v), 2); };
	const auto u32 = [&zip](uint32_t v) { zip.append(reinterpret_cast<const char*>(&v), 4); };
	u32(0x04034b50); u16(20); u16(0); u16(0); u16(0); u16(0); u32(0); u32(content.size()); u32(content.size()); u16(name.size()); u16(0);
	zip += name + content;
	const auto central = static_cast<uint32_t>(zip.size());
	u32(0x02014b50); u16(20); u16(20); u16(0); u16(0); u16(0); u16(0); u32(0); u32(content.size()); u32(content.size()); u16(name.size());
	u16(0); u16(0); u16(0); u16(0); u32(0); u32(0);
	zip += name;
	const auto centralSize = static_cast<uint32_t>(zip.size()) - central;
	u32(0x06054b50); u16(0); u16(0); u16(1); u16(1); u32(centralSize); u32(central); u16(0);
	EXPECT_EQ(UgcBricks::ReadZipEntry(zip, "materials.XML"), content);
	EXPECT_FALSE(UgcBricks::ReadZipEntry(zip, "Other.xml"));
}

TEST(UgcJobs, AddsTheDownloadForBothClientModes) {
	UgcStorage::Files files;
	UgcJobs::AddDownload(files, "icon.dds", "abc");
	EXPECT_EQ(ZCompression::Gunzip(files.at("icon.dds.gz")).value_or(""), "abc");
	std::istringstream sd0(files.at("icon.dds.sd0"));
	EXPECT_EQ(Sd0(sd0).GetAsStringUncompressed(), "abc");
	std::string md5;
	uint32_t size{};
	ASSERT_TRUE(UgcFormats::ReadChecksumXml(files.at("icon.dds.checksum"), md5, size));
	EXPECT_EQ(md5, "900150983cd24fb0d6963f7d28e17f72");
	EXPECT_EQ(size, 3u);
}

TEST(UgcStorage, WritesListsAndEvicts) {
	UgcStorage storage(TempFolder("storage"));
	std::string error;
	ASSERT_TRUE(storage.Write(UgcStorage::Kind::MODEL, 1001, { { "icon.png", std::string(100, 'a') } }, error)) << error;
	ASSERT_TRUE(storage.Write(UgcStorage::Kind::MODULAR, 2002, { { "icon.png", std::string(100, 'b') } }, error)) << error;
	ASSERT_TRUE(storage.Write(UgcStorage::Kind::MODEL, 1001, { { "icon.png", std::string(50, 'c') } }, error)) << error; // replaced
	EXPECT_TRUE(storage.File(UgcStorage::Kind::MODEL, 1001, "icon.png"));
	// The version before is kept to compare with
	const auto previous = storage.File(UgcStorage::Kind::MODEL, 1001, "previous.icon.png");
	ASSERT_TRUE(previous);
	EXPECT_EQ(std::filesystem::file_size(*previous), 100u);
	EXPECT_FALSE(storage.File(UgcStorage::Kind::MODEL, 1001, "../../etc/passwd"));
	EXPECT_EQ(storage.List().size(), 2u);
	std::filesystem::last_write_time(storage.Folder(UgcStorage::Kind::MODULAR, 2002), std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));
	const auto removed = storage.Evict(160);
	ASSERT_EQ(removed.size(), 1u);
	EXPECT_EQ(removed[0].id, 2002);
	EXPECT_TRUE(storage.File(UgcStorage::Kind::MODEL, 1001, "icon.png"));
	std::filesystem::remove_all(storage.GetRoot());
}

TEST(UgcThrottle, KeepsUnderTheBudget) {
	int from = -1, to = -1;
	EXPECT_TRUE(UgcThrottle::ParseHours("22-6", from, to));
	EXPECT_TRUE(UgcThrottle::InHours(23, from, to));
	EXPECT_TRUE(UgcThrottle::InHours(3, from, to));
	EXPECT_FALSE(UgcThrottle::InHours(12, from, to));
	EXPECT_FALSE(UgcThrottle::ParseHours("", from, to));
	EXPECT_FALSE(UgcThrottle::ParseHours("25-3", from, to));
	EXPECT_FALSE(UgcThrottle::InHours(3, -1, -1));

	// 0.6 s of CPU work at a quarter of a CPU takes at least (0.6 - the burst) / 0.25 s
	UgcThrottle::SetBudget(0.25);
	UgcThrottle::Begin();
	const auto start = std::chrono::steady_clock::now();
	const double cpuStart = UgcThrottle::ThreadCpuSeconds();
	volatile double sink = 0.0;
	while (UgcThrottle::ThreadCpuSeconds() - cpuStart < 0.6) {
		for (int i = 0; i < 10000; i++) sink = sink + std::sqrt(static_cast<double>(i));
		UgcThrottle::Checkpoint();
	}
	const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	UgcThrottle::SetBudget(0.0);
	EXPECT_GE(wall, 1.2);
	EXPECT_GT(UgcThrottle::GetStats().sleptMs, 0u);
}

TEST(UgcModularKey, SameModulesSameKey) {
	// However the modules are written or ordered, the combination is the same; its files are stored once
	EXPECT_EQ(UgcModularKey::Normalize("1:4715+1:4713+1:4714"), "4713-4714-4715");
	EXPECT_EQ(UgcModularKey::Normalize("1:4713;1:4714,1:4715"), "4713-4714-4715");
	EXPECT_EQ(UgcModularKey::Normalize("4714+4715+4713+1:4713"), "4713-4714-4715");
	EXPECT_EQ(UgcModularKey::Normalize(""), "");
	EXPECT_EQ(UgcModularKey::Normalize("1:abc+"), "");
	EXPECT_NE(UgcModularKey::Normalize("1:4713+1:4714+1:4716"), UgcModularKey::Normalize("1:4713+1:4714+1:4715"));
	const auto id = UgcModularKey::StorageId("4713-4714-4715");
	EXPECT_GT(id, 0);
	EXPECT_EQ(id, UgcModularKey::StorageId(UgcModularKey::Normalize("1:4715+1:4714+1:4713")));
	EXPECT_NE(id, UgcModularKey::StorageId("4713-4714-4716"));

	// Two builds of the same modules find the one set of files
	UgcStorage storage(TempFolder("combo"));
	std::string error;
	ASSERT_TRUE(storage.Write(UgcStorage::Kind::MODULAR, id, { { "icon.png", "png" } }, error)) << error;
	EXPECT_TRUE(storage.File(UgcStorage::Kind::MODULAR, UgcModularKey::StorageId(UgcModularKey::Normalize("1:4713+1:4714+1:4715")), "icon.png"));
	EXPECT_TRUE(storage.File(UgcStorage::Kind::MODULAR, UgcModularKey::StorageId(UgcModularKey::Normalize("1:4714+1:4715+1:4713")), "icon.png"));
	std::filesystem::remove_all(storage.GetRoot());
}

TEST(UgcDebounce, WaitsForTheQuietPeriod) {
	EXPECT_EQ(UgcDebounce::ProcessAfter(1000, 120), 1120);
	EXPECT_EQ(UgcDebounce::ProcessAfter(1000, 0), 0);
	EXPECT_EQ(UgcDebounce::ProcessAfter(1000, -5), 0);
	EXPECT_FALSE(UgcDebounce::Due(1120, 1100, false)); // saved 100 s ago: still quiet
	EXPECT_TRUE(UgcDebounce::Due(1120, 1120, false));
	EXPECT_TRUE(UgcDebounce::Due(1120, 1100, true));   // a client asked for it
	EXPECT_TRUE(UgcDebounce::Due(0, 5, false));        // expedited or saved without a wait
	// A new save starts the wait again
	const auto first = UgcDebounce::ProcessAfter(1000, 120), second = UgcDebounce::ProcessAfter(1100, 120);
	EXPECT_FALSE(UgcDebounce::Due(std::max(first, second), 1150, false));
}

TEST(UgcStates, NamesComeFromTheEnum) {
	EXPECT_EQ(IUgc::ProcessStateName(IUgc::eProcessState::EMPTY), "empty");
	EXPECT_EQ(IUgc::ProcessStateName(IUgc::eProcessState::FAILED), "failed");
	EXPECT_EQ(IUgc::ParseProcessState("empty"), IUgc::eProcessState::EMPTY);
	EXPECT_EQ(IUgc::ParseProcessState("pending"), IUgc::eProcessState::PENDING);
	EXPECT_FALSE(IUgc::ParseProcessState("nonsense").has_value());
	EXPECT_EQ(magic_enum::enum_count<IUgc::eProcessState>(), 4u);
}

TEST(UgcIconPose, AnglesRoundTrip) {
	// The camera's direction and back
	for (const float yaw : { -170.0f, -53.0f, 0.0f, 21.0f, 90.0f, 179.0f }) {
		for (const float pitch : { -80.0f, -10.0f, 0.0f, 19.54f, 60.0f }) {
			const auto direction = UgcIconPose::CameraDirection(yaw, pitch);
			EXPECT_NEAR(glm::length(direction), 1.0f, 1e-5f);
			const auto angles = UgcIconPose::DirectionAngles(direction * 3.0f);
			EXPECT_NEAR(angles.x, yaw, 1e-3f);
			EXPECT_NEAR(angles.y, pitch, 1e-3f);
		}
	}
	// Yaw 0 looks from +Z, yaw 90 from +X, pitch 90 from above
	EXPECT_NEAR(UgcIconPose::CameraDirection(0, 0).z, 1.0f, 1e-6f);
	EXPECT_NEAR(UgcIconPose::CameraDirection(90, 0).x, 1.0f, 1e-6f);
	EXPECT_NEAR(UgcIconPose::CameraDirection(0, 90).y, 1.0f, 1e-6f);

	// The model's rotation and back (Ry * Rx * Rz)
	for (const auto& angles : { glm::vec3(0), glm::vec3(30, 20, 10), glm::vec3(-120, -45, 170), glm::vec3(90, 89, -90), glm::vec3(179, 0, -179) }) {
		const auto rotation = UgcIconPose::ModelRotation(angles.x, angles.y, angles.z);
		const auto back = UgcIconPose::RotationAngles(rotation);
		EXPECT_NEAR(back.x, angles.x, 1e-2f);
		EXPECT_NEAR(back.y, angles.y, 1e-2f);
		EXPECT_NEAR(back.z, angles.z, 1e-2f);
		// Same matrix from the angles found
		const auto again = UgcIconPose::ModelRotation(back.x, back.y, back.z);
		for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) EXPECT_NEAR(again[c][r], rotation[c][r], 1e-4f);
	}
	// The order: yaw turns +X towards -Z, pitch turns +Y towards +Z, roll turns +X towards +Y, applied roll first
	const auto yawed = UgcIconPose::ModelRotation(90, 0, 0) * glm::vec4(1, 0, 0, 0);
	EXPECT_NEAR(yawed.z, -1.0f, 1e-5f);
	const auto pitched = UgcIconPose::ModelRotation(0, 90, 0) * glm::vec4(0, 1, 0, 0);
	EXPECT_NEAR(pitched.z, 1.0f, 1e-5f);
	const auto rolled = UgcIconPose::ModelRotation(0, 0, 90) * glm::vec4(1, 0, 0, 0);
	EXPECT_NEAR(rolled.y, 1.0f, 1e-5f);
	const auto both = UgcIconPose::ModelRotation(90, 0, 90) * glm::vec4(1, 0, 0, 0); // rolled to +Y, which the yaw leaves
	EXPECT_NEAR(both.y, 1.0f, 1e-5f);
	// Glm's own YXZ Euler matrix agrees
	const auto glmYxz = glm::rotate(glm::rotate(glm::rotate(glm::mat4(1.0f), glm::radians(30.0f), glm::vec3(0, 1, 0)), glm::radians(20.0f), glm::vec3(1, 0, 0)), glm::radians(10.0f), glm::vec3(0, 0, 1));
	const auto ours = UgcIconPose::ModelRotation(30, 20, 10);
	for (int c = 0; c < 4; c++) for (int r = 0; r < 4; r++) EXPECT_NEAR(ours[c][r], glmYxz[c][r], 1e-6f);
}

TEST(UgcIconPose, FramingFillsTheIcon) {
	const std::vector<glm::vec3> box = { { -1, 0, -2 }, { 3, 0, -2 }, { -1, 2, -2 }, { 3, 2, -2 }, { -1, 0, 1 }, { 3, 0, 1 }, { -1, 2, 1 }, { 3, 2, 1 } };
	UgcIconPose::Camera camera{ 53.36f, 19.54f, 39.6f, 1.0f, 0.0f, 0.0f };
	auto frame = UgcIconPose::Compute({ &box }, camera);
	ASSERT_TRUE(frame.ok);
	EXPECT_NEAR(frame.distance, frame.radius / std::sin(glm::radians(39.6f) * 0.5f), 1e-4f);
	float minX = 2, maxX = -2, minY = 2, maxY = -2;
	for (const auto& p : box) {
		const auto point = frame.IconPoint(p);
		minX = std::min(minX, point.x), maxX = std::max(maxX, point.x), minY = std::min(minY, point.y), maxY = std::max(maxY, point.y);
	}
	// Margin 1: the larger side spans the icon exactly, both centred
	EXPECT_NEAR(std::max(maxX - minX, maxY - minY), 1.0f, 1e-4f);
	EXPECT_NEAR((minX + maxX) * 0.5f, 0.5f, 1e-4f);
	EXPECT_NEAR((minY + maxY) * 0.5f, 0.5f, 1e-4f);

	// The icon's rectangle in NDC maps back onto the icon's corners, also shifted and with a border
	camera.margin = 1.5f;
	camera.offsetX = 0.2f;
	camera.offsetY = -0.1f;
	frame = UgcIconPose::Compute({ &box }, camera);
	const auto rect = frame.IconRect();
	const auto corner = [&](float ndcX, float ndcY) {
		// A point at that NDC place: through the inverse view-projection
		const auto world = glm::inverse(frame.viewProjection) * glm::vec4(ndcX, ndcY, 0.5f, 1.0f);
		return frame.IconPoint(glm::vec3(world) / world.w);
	};
	const auto topLeft = corner(rect.x, rect.w), bottomRight = corner(rect.z, rect.y);
	EXPECT_NEAR(topLeft.x, 0.0f, 1e-3f);
	EXPECT_NEAR(topLeft.y, 0.0f, 1e-3f);
	EXPECT_NEAR(bottomRight.x, 1.0f, 1e-3f);
	EXPECT_NEAR(bottomRight.y, 1.0f, 1e-3f);
	// The model's projected size is the icon's over the margin
	minX = 2, maxX = -2;
	for (const auto& p : box) minX = std::min(minX, frame.IconPoint(p).x), maxX = std::max(maxX, frame.IconPoint(p).x);
	float minY2 = 2, maxY2 = -2;
	for (const auto& p : box) minY2 = std::min(minY2, frame.IconPoint(p).y), maxY2 = std::max(maxY2, frame.IconPoint(p).y);
	EXPECT_NEAR(std::max(maxX - minX, maxY2 - minY2), 1.0f / 1.5f, 1e-4f);
	EXPECT_NEAR((minX + maxX) * 0.5f, 0.7f, 1e-4f);
	EXPECT_NEAR((minY2 + maxY2) * 0.5f, 0.6f, 1e-4f);
}

TEST(UgcIconPose, MatchesTheEditorsFixture) {
	// The same numbers the dashboard's editor math (ugc-pose-math.js) is checked against
	std::ifstream file(UGC_POSE_FIXTURE);
	const auto fixture = nlohmann::json::parse(file, nullptr, false);
	ASSERT_TRUE(fixture.is_object());
	std::vector<glm::vec3> positions;
	const auto& flat = fixture["positions"];
	for (size_t i = 0; i + 2 < flat.size(); i += 3) positions.emplace_back(flat[i].get<float>(), flat[i + 1].get<float>(), flat[i + 2].get<float>());
	for (const auto& c : fixture["cases"]) {
		const auto& pose = c["pose"];
		const auto rotation = UgcIconPose::ModelRotation(pose["modelYaw"].get<float>(), pose["modelPitch"].get<float>(), pose["modelRoll"].get<float>());
		std::vector<glm::vec3> turned;
		for (const auto& p : positions) turned.emplace_back(rotation * glm::vec4(p, 1.0f));
		const auto frame = UgcIconPose::Compute({ &turned }, { pose["yaw"].get<float>(), pose["pitch"].get<float>(), pose["fov"].get<float>(),
			pose["margin"].get<float>(), pose["offsetX"].get<float>(), pose["offsetY"].get<float>() });
		ASSERT_TRUE(frame.ok);
		for (int k = 0; k < 3; k++) EXPECT_NEAR(frame.center[k], c["center"][k].get<float>(), 1e-4f);
		for (int k = 0; k < 3; k++) EXPECT_NEAR(frame.eye[k], c["eye"][k].get<float>(), 1e-3f);
		EXPECT_NEAR(frame.scale, c["scale"].get<float>(), 1e-4f);
		for (size_t v = 0; v < turned.size(); v++) {
			const auto point = frame.IconPoint(turned[v]);
			EXPECT_NEAR(point.x, c["iconPoints"][v][0].get<float>(), 1e-4f) << v;
			EXPECT_NEAR(point.y, c["iconPoints"][v][1].get<float>(), 1e-4f) << v;
		}
	}
}

TEST(UgcThrottle, CancelStopsJobsAtTheirNextCheckpoint) {
	UgcThrottle::Cancel(true);
	EXPECT_TRUE(UgcThrottle::IsCancelled());
	EXPECT_THROW(UgcThrottle::Checkpoint(), UgcThrottle::Cancelled);
	UgcThrottle::Cancel(false);
	EXPECT_NO_THROW(UgcThrottle::Checkpoint());
}

TEST(UgcJobs, IconDrawnAgainChangesTheMakesTime) {
	double change = 0.0;
	const auto updated = UgcJobs::WithIconTime(R"({"bricks":3,"ms":{"build":100,"icon":40,"total":500}})", 70.4, change);
	ASSERT_TRUE(updated);
	const auto stats = nlohmann::json::parse(*updated);
	EXPECT_EQ(stats["ms"]["icon"], 70);
	EXPECT_EQ(stats["ms"]["total"], 530);
	EXPECT_EQ(stats["ms"]["build"], 100);
	EXPECT_EQ(stats["bricks"], 3);
	EXPECT_NEAR(change, 30.4, 1e-9);
	// Stats from before the icon was timed: all of the new icon's time is added
	const auto old = UgcJobs::WithIconTime(R"({"ms":{"total":500}})", 20.0, change);
	ASSERT_TRUE(old);
	EXPECT_EQ(nlohmann::json::parse(*old)["ms"]["total"], 520);
	EXPECT_FALSE(UgcJobs::WithIconTime("not json", 20.0, change));
}

TEST(UgcIconParams, OneListDrivesEverything) {
	// Every parameter has a setting, a range holding its default, and something it changes
	for (const auto& param : UgcIconParams::List()) {
		EXPECT_TRUE(param.setting.starts_with("icon_")) << param.key;
		EXPECT_LE(param.min, param.defaultValue) << param.key;
		EXPECT_GE(param.max, param.defaultValue) << param.key;
		EXPECT_TRUE(param.apply) << param.key;
		EXPECT_EQ(UgcIconParams::Find(param.key), &param);
	}
	const auto values = UgcIconParams::Parse(R"({"yaw":10,"pitch":200,"margin":0,"offsetX":0.1,"unknown":1,"fov":"wide","exposure":1.5})");
	EXPECT_FLOAT_EQ(values.at("yaw"), 10.0f);
	EXPECT_FLOAT_EQ(values.at("pitch"), 89.0f); // clamped
	EXPECT_FLOAT_EQ(values.at("margin"), 0.5f);
	EXPECT_FALSE(values.contains("fov"));      // not a number
	EXPECT_FALSE(values.contains("unknown"));
	EXPECT_TRUE(UgcIconParams::Parse("not json").empty());
	EXPECT_EQ(UgcIconParams::Parse(UgcIconParams::ToJson(values)), values);

	// Settings, then values over them
	auto options = UgcIconParams::FromSettings([](const std::string& key) -> std::optional<std::string> {
		if (key == "icon_fov") return "33";
		if (key == "icon_ambient") return "nonsense";
		return std::nullopt;
	});
	EXPECT_FLOAT_EQ(options.fovDegrees, 33.0f);
	EXPECT_FLOAT_EQ(options.ambient, UgcIconParams::Find("ambient")->defaultValue);
	UgcIconParams::Apply(options, values);
	EXPECT_FLOAT_EQ(options.yawDegrees, 10.0f);
	EXPECT_FLOAT_EQ(options.fovDegrees, 33.0f); // not in the values: the setting stays
	EXPECT_FLOAT_EQ(options.exposure, 1.5f);
	EXPECT_FLOAT_EQ(options.offsetX, 0.1f);
	UgcIconParams::Apply(options, { { "aoStrength", 0.5f } });
	EXPECT_TRUE(options.ao.enabled);
}

TEST(Cop2, PreservesEditableSource) {
	const std::string source = "<LXFML versionMajor=\"5\"><Bricks/></LXFML>";
	const auto packed = Sd0::Compress(source);
	EXPECT_EQ(UgcJobs::LxfmlFromBlob(source), source);
	EXPECT_EQ(UgcJobs::LxfmlFromBlob(packed), source);
	EXPECT_EQ(UgcSource::Packet(packed), packed);
	EXPECT_EQ(UgcSource::Xml(UgcSource::Packet(source)), source);
}

TEST(Cop2, MissingWorkerDoesNotPublish) {
	UgcJobs::Settings settings;
	settings.executable = TempFolder("missing") / "missing";
	const auto result = UgcJobs::ProcessModel("<LXFML><Bricks><Brick designID=\"3001\"/></Bricks></LXFML>", settings);
	EXPECT_FALSE(result.ok);
	EXPECT_TRUE(result.files.empty());
	EXPECT_NE(result.error.find("cop2_path"), std::string::npos);
}

TEST(UgcStorage, ADiscardedBakeNeverReplacesTheServedFiles) {
	UgcStorage storage(TempFolder("staged"));
	const auto kind = UgcStorage::Kind::MODEL;
	std::string error;
	ASSERT_TRUE(storage.Write(kind, 1, { {"icon.png", "old"} }, error));
	std::shared_ptr<UgcStorage::Staged> next;
	ASSERT_TRUE(storage.Stage(kind, 1, { {"icon.png", "stale"} }, error, next));
	next.reset();
	ASSERT_TRUE(storage.File(kind, 1, "icon.png"));
	EXPECT_EQ(std::filesystem::file_size(*storage.File(kind, 1, "icon.png")), 3);
	ASSERT_TRUE(storage.Stage(kind, 1, { {"icon.png", "newest"} }, error, next));
	ASSERT_TRUE(next->Publish(error));
	EXPECT_EQ(std::filesystem::file_size(*storage.File(kind, 1, "icon.png")), 6);
	EXPECT_EQ(std::filesystem::file_size(*storage.File(kind, 1, "previous.icon.png")), 3);
}

TEST(Cop2, AcceptsOnlyNativeDeviceOverrides) {
	UgcProcessOptions::Choice choice;
	EXPECT_TRUE(UgcProcessOptions::Parse("cpu", choice));
	EXPECT_TRUE(UgcProcessOptions::Parse("auto", choice));
	EXPECT_TRUE(UgcProcessOptions::Parse("gpu", choice));
	EXPECT_FALSE(UgcProcessOptions::Parse("gpu cpu", choice));
	EXPECT_FALSE(UgcProcessOptions::Parse("--threads", choice));
}

TEST(Cop2, RejectsOversizedModelsBeforeLaunching) {
	UgcJobs::Settings settings;
	settings.maxBricks = 1;
	const auto result = UgcJobs::ProcessModel("<LXFML><Bricks><Brick designID='1'/><Brick designID='2'/></Bricks></LXFML>", settings);
	EXPECT_FALSE(result.ok);
	EXPECT_TRUE(result.files.empty());
	EXPECT_NE(result.error.find("max_model_bricks"), std::string::npos);
}

TEST(Cop2, EmptySavesAndWhitespace) {
	EXPECT_EQ(UgcJobs::CountParts("<Bricks><Brick\ndesignID='1'/><Brick\tdesignID='2'/></Bricks>"), 2u);
	const std::string empty = "\xEF\xBB\xBF<LXFML><Bricks/></LXFML>";
	EXPECT_EQ(UgcJobs::LxfmlFromBlob(empty), empty);
	EXPECT_TRUE(UgcJobs::ProcessModel(empty, {}).empty);
	EXPECT_FALSE(UgcJobs::ProcessModel("<LXFML>", {}).empty);
}

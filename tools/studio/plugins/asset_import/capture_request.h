#pragma once

#include "import_assets.h"
#include "pose_camera.h"

#include <optional>

namespace ergo::studio::plugins::asset_import {

struct CaptureRequest {
    std::string name;
    std::filesystem::path definition;
    std::filesystem::path source;
    std::string revision;
    bool capture = false;
    bool explicit_request = false;
    // Pose-camera overrides (pose_camera.h). When any is set, the preview
    // window adopts them and a capture is taken with the pose deformation
    // applied; otherwise captures stay neutral for comparable thumbnails.
    std::string pose_preset;
    std::optional<float> azimuth_deg;
    std::optional<float> elevation_deg;
    std::optional<float> fov_deg;
    std::optional<float> pose_amount;
    // Display mode override (?mode=cel|wire|celwire|formula, or ?wire=1). Counts
    // as specifying the shot, like the pose fields: a capture with a mode
    // is taken as asked, not as a neutral catalog thumbnail.
    std::optional<PreviewDisplayMode> display_mode;
    // Procedural face features (?face=1 fragment SDF, ?face=2 tessellated,
    // ?face=0 off; ?facepreset=generic|banko|suihime). Specifying either
    // makes the capture non-neutral, like the display mode; unspecified
    // captures keep the painted texture (face off by default).
    std::optional<FaceFeatureMode> face_mode;
    std::optional<FaceFeaturePreset> face_preset;
    // Glasses cheat on/off (?glasses=1|0). Only applies with the SDF
    // face on; specifying it counts as specifying the shot like face.
    std::optional<bool> glasses_correction;
    // Mj four-point lighting (?light=mj|off, ?lights=0..15 mask).
    // Specifying either counts as specifying the shot like face.
    std::optional<bool> mj_lighting;
    std::optional<unsigned> mj_light_mask;
    bool pose_specified() const {
        return !pose_preset.empty() || azimuth_deg || elevation_deg || fov_deg || pose_amount
            || display_mode.has_value() || face_mode.has_value()
            || face_preset.has_value() || glasses_correction.has_value()
            || mj_lighting.has_value() || mj_light_mask.has_value();
    }
};

using RequestPreview = std::function<bool(CaptureRequest)>;

std::string asset_revision(const std::string& definition, const std::filesystem::path& source);
bool store_capture(IAssetCatalog& catalog, const CaptureRequest& request, const std::string& png);
bool has_capture(const CatalogEntry& entry, const std::string& revision);
std::optional<std::string> read_capture(const CatalogEntry& entry, const std::string& revision);

} // namespace ergo::studio::plugins::asset_import

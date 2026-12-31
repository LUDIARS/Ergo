#pragma once

#include "import_assets.h"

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
    bool pose_specified() const {
        return !pose_preset.empty() || azimuth_deg || elevation_deg || fov_deg || pose_amount;
    }
};

using RequestPreview = std::function<bool(CaptureRequest)>;

std::string asset_revision(const std::string& definition, const std::filesystem::path& source);
bool store_capture(IAssetCatalog& catalog, const CaptureRequest& request, const std::string& png);
bool has_capture(const CatalogEntry& entry, const std::string& revision);
std::optional<std::string> read_capture(const CatalogEntry& entry, const std::string& revision);

} // namespace ergo::studio::plugins::asset_import

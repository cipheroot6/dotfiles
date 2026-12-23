// Generated from config/settings.json; do not edit.
#pragma once

#include <algorithm>
#include <cmath>
#include <expected>
#include <optional>
#include <stdexcept>

#include "config_settings_generated.hpp"

namespace hyprimate::config {

namespace detail {
// Non-finite values read as the schema minimum, which turns a strength or drain off.
inline double clamp_float(float value, double low, double high) noexcept {
    return std::isfinite(value) ? std::clamp(static_cast<double>(value), low, high) : low;
}

inline double clamp_float(float value, double low) noexcept {
    return std::isfinite(value) ? std::max(static_cast<double>(value), low) : low;
}

inline int clamp_int(long long value, long long low, long long high) noexcept {
    return static_cast<int>(std::clamp(value, low, high));
}

inline Backend parse_backend(const std::string& text) noexcept {
    if (text == "native") {
        return Backend::Native;
    }
    if (text == "package") {
        return Backend::Package;
    }
    return Backend::Package;
}

inline Shape parse_shape(const std::string& text) noexcept {
    if (text == "pillow") {
        return Shape::Pillow;
    }
    if (text == "ellipse") {
        return Shape::Ellipse;
    }
    if (text == "circle") {
        return Shape::Circle;
    }
    return Shape::Pillow;
}

inline DefaultAnimationEdge parse_default_animation_edge(const std::string& text) noexcept {
    if (text == "bottom") {
        return DefaultAnimationEdge::Bottom;
    }
    if (text == "top") {
        return DefaultAnimationEdge::Top;
    }
    if (text == "left") {
        return DefaultAnimationEdge::Left;
    }
    if (text == "right") {
        return DefaultAnimationEdge::Right;
    }
    return DefaultAnimationEdge::Bottom;
}

inline EdgeBounds parse_edge_bounds(const std::string& text) noexcept {
    if (text == "screen") {
        return EdgeBounds::Screen;
    }
    if (text == "work_area") {
        return EdgeBounds::WorkArea;
    }
    return EdgeBounds::Screen;
}

inline CrumpleOrigin parse_crumple_origin(const std::string& text) noexcept {
    if (text == "center") {
        return CrumpleOrigin::Center;
    }
    if (text == "random") {
        return CrumpleOrigin::Random;
    }
    if (text == "cursor") {
        return CrumpleOrigin::Cursor;
    }
    if (text == "left") {
        return CrumpleOrigin::Left;
    }
    if (text == "right") {
        return CrumpleOrigin::Right;
    }
    if (text == "top") {
        return CrumpleOrigin::Top;
    }
    if (text == "bottom") {
        return CrumpleOrigin::Bottom;
    }
    return CrumpleOrigin::Center;
}

inline ForceDirection parse_force_direction(const std::string& text) noexcept {
    if (text == "inward") {
        return ForceDirection::Inward;
    }
    if (text == "directional") {
        return ForceDirection::Directional;
    }
    if (text == "rotational") {
        return ForceDirection::Rotational;
    }
    return ForceDirection::Inward;
}

inline SimulationQuality parse_simulation_quality(const std::string& text) noexcept {
    if (text == "adaptive") {
        return SimulationQuality::Adaptive;
    }
    if (text == "low") {
        return SimulationQuality::Low;
    }
    if (text == "medium") {
        return SimulationQuality::Medium;
    }
    if (text == "high") {
        return SimulationQuality::High;
    }
    return SimulationQuality::Adaptive;
}

inline std::optional<Flags<LoneWindowSides>> parse_lone_window_sides(const std::string& text) noexcept {
    Flags<LoneWindowSides> result;
    std::size_t start = 0;
    while (true) {
        const auto END = text.find(',', start);
        const auto FIRST = text.find_first_not_of(" \t", start);
        if (FIRST == std::string::npos || (END != std::string::npos && FIRST >= END)) {
            return std::nullopt;
        }
        const auto LAST = text.find_last_not_of(" \t", END == std::string::npos ? END : END - 1);
        const auto LENGTH = (LAST - FIRST) + 1;
        if (text.compare(FIRST, LENGTH, "all") == 0) {
            result.bits = 15;
        } else if (text.compare(FIRST, LENGTH, "top") == 0) {
            result.bits |= 1U;
        } else if (text.compare(FIRST, LENGTH, "bottom") == 0) {
            result.bits |= 2U;
        } else if (text.compare(FIRST, LENGTH, "left") == 0) {
            result.bits |= 4U;
        } else if (text.compare(FIRST, LENGTH, "right") == 0) {
            result.bits |= 8U;
        } else {
            return std::nullopt;
        }
        if (END == std::string::npos) {
            break;
        }
        start = END + 1;
    }
    return result;
}

inline Direction parse_direction(const std::string& text) noexcept {
    if (text == "inside") {
        return Direction::Inside;
    }
    if (text == "top") {
        return Direction::Top;
    }
    if (text == "bottom") {
        return Direction::Bottom;
    }
    if (text == "left") {
        return Direction::Left;
    }
    if (text == "right") {
        return Direction::Right;
    }
    return Direction::Inside;
}

inline Side parse_side(const std::string& text) noexcept {
    if (text == "auto") {
        return Side::Auto;
    }
    if (text == "nearest") {
        return Side::Nearest;
    }
    if (text == "origin") {
        return Side::Origin;
    }
    if (text == "top") {
        return Side::Top;
    }
    if (text == "bottom") {
        return Side::Bottom;
    }
    if (text == "left") {
        return Side::Left;
    }
    if (text == "right") {
        return Side::Right;
    }
    return Side::Auto;
}

inline WorkspaceStyle parse_workspace_style(const std::string& text) noexcept {
    if (text == "rotation") {
        return WorkspaceStyle::Rotation;
    }
    if (text == "planet_hop") {
        return WorkspaceStyle::PlanetHop;
    }
    if (text == "cube") {
        return WorkspaceStyle::Cube;
    }
    if (text == "lava") {
        return WorkspaceStyle::Lava;
    }
    return WorkspaceStyle::Rotation;
}

inline RotationBackend parse_rotation_backend(const std::string& text) noexcept {
    if (text == "native") {
        return RotationBackend::Native;
    }
    if (text == "package") {
        return RotationBackend::Package;
    }
    return RotationBackend::Native;
}

inline PlanetHopBackend parse_planet_hop_backend(const std::string& text) noexcept {
    if (text == "native") {
        return PlanetHopBackend::Native;
    }
    if (text == "package") {
        return PlanetHopBackend::Package;
    }
    return PlanetHopBackend::Native;
}

inline CubeBackend parse_cube_backend(const std::string& text) noexcept {
    if (text == "native") {
        return CubeBackend::Native;
    }
    if (text == "package") {
        return CubeBackend::Package;
    }
    return CubeBackend::Native;
}

inline LavaBackend parse_lava_backend(const std::string& text) noexcept {
    if (text == "native") {
        return LavaBackend::Native;
    }
    if (text == "package") {
        return LavaBackend::Package;
    }
    return LavaBackend::Native;
}

inline RotationGapFillStyle parse_rotation_gap_fill_style(const std::string& text) noexcept {
    if (text == "morph") {
        return RotationGapFillStyle::Morph;
    }
    if (text == "background") {
        return RotationGapFillStyle::Background;
    }
    if (text == "wallpaper") {
        return RotationGapFillStyle::Wallpaper;
    }
    if (text == "still") {
        return RotationGapFillStyle::Still;
    }
    return RotationGapFillStyle::Still;
}

inline PlanetHopWindowMode parse_planet_hop_window_mode(const std::string& text) noexcept {
    if (text == "surface") {
        return PlanetHopWindowMode::Surface;
    }
    if (text == "floating") {
        return PlanetHopWindowMode::Floating;
    }
    if (text == "fade") {
        return PlanetHopWindowMode::Fade;
    }
    return PlanetHopWindowMode::Surface;
}

inline PlanetHopOverlayMode parse_planet_hop_overlay_mode(const std::string& text) noexcept {
    if (text == "world") {
        return PlanetHopOverlayMode::World;
    }
    if (text == "hud") {
        return PlanetHopOverlayMode::Hud;
    }
    if (text == "fade") {
        return PlanetHopOverlayMode::Fade;
    }
    return PlanetHopOverlayMode::Fade;
}

inline PlanetHopPlanetLayout parse_planet_hop_planet_layout(const std::string& text) noexcept {
    if (text == "focused") {
        return PlanetHopPlanetLayout::Focused;
    }
    if (text == "monitor") {
        return PlanetHopPlanetLayout::Monitor;
    }
    if (text == "all") {
        return PlanetHopPlanetLayout::All;
    }
    if (text == "solar_system") {
        return PlanetHopPlanetLayout::SolarSystem;
    }
    return PlanetHopPlanetLayout::Focused;
}

inline CubeVariant parse_cube_variant(const std::string& text) noexcept {
    if (text == "solid") {
        return CubeVariant::Solid;
    }
    if (text == "inside_out") {
        return CubeVariant::InsideOut;
    }
    return CubeVariant::Solid;
}

inline LavaVariant parse_lava_variant(const std::string& text) noexcept {
    if (text == "cooling_flow") {
        return LavaVariant::CoolingFlow;
    }
    if (text == "basalt_flow") {
        return LavaVariant::BasaltFlow;
    }
    if (text == "pahoehoe") {
        return LavaVariant::Pahoehoe;
    }
    if (text == "crust_plates") {
        return LavaVariant::CrustPlates;
    }
    return LavaVariant::CrustPlates;
}

inline LavaWindowBehavior parse_lava_window_behavior(const std::string& text) noexcept {
    if (text == "melt_with_workspace") {
        return LavaWindowBehavior::MeltWithWorkspace;
    }
    if (text == "burn_up") {
        return LavaWindowBehavior::BurnUp;
    }
    return LavaWindowBehavior::MeltWithWorkspace;
}

inline Style parse_style(const std::string& text) noexcept {
    if (text == "liquid") {
        return Style::Liquid;
    }
    if (text == "paper") {
        return Style::Paper;
    }
    if (text == "cloth") {
        return Style::Cloth;
    }
    if (text == "swarm") {
        return Style::Swarm;
    }
    if (text == "bubble") {
        return Style::Bubble;
    }
    if (text == "smoke") {
        return Style::Smoke;
    }
    if (text == "burn") {
        return Style::Burn;
    }
    if (text == "construction") {
        return Style::Construction;
    }
    return Style::Liquid;
}

inline ClosingStyle parse_closing_style(const std::string& text) noexcept {
    if (text == "consume") {
        return ClosingStyle::Consume;
    }
    if (text == "curl") {
        return ClosingStyle::Curl;
    }
    return ClosingStyle::Curl;
}

inline DebrisDirection parse_debris_direction(const std::string& text) noexcept {
    if (text == "natural") {
        return DebrisDirection::Natural;
    }
    if (text == "fall") {
        return DebrisDirection::Fall;
    }
    if (text == "rise") {
        return DebrisDirection::Rise;
    }
    if (text == "wind") {
        return DebrisDirection::Wind;
    }
    return DebrisDirection::Natural;
}

inline PaperMoveStyle parse_paper_move_style(const std::string& text) noexcept {
    if (text == "flutter") {
        return PaperMoveStyle::Flutter;
    }
    if (text == "glide") {
        return PaperMoveStyle::Glide;
    }
    return PaperMoveStyle::Flutter;
}

inline Variant parse_variant(const std::string& text) noexcept {
    if (text == "native") {
        return Variant::Native;
    }
    if (text == "crew_carry") {
        return Variant::CrewCarry;
    }
    if (text == "crane") {
        return Variant::Crane;
    }
    if (text == "piece_by_piece") {
        return Variant::PieceByPiece;
    }
    return Variant::CrewCarry;
}

} // namespace detail

struct SConfigValues {
    SP<Config::Values::CStringValue> m_globalLiquidBackend;
    CConfigValue<Config::STRING> m_globalLiquidBackendSet;
    SP<Config::Values::CStringValue> m_globalPaperBackend;
    CConfigValue<Config::STRING> m_globalPaperBackendSet;
    SP<Config::Values::CStringValue> m_globalClothBackend;
    CConfigValue<Config::STRING> m_globalClothBackendSet;
    SP<Config::Values::CStringValue> m_globalBubbleBackend;
    CConfigValue<Config::STRING> m_globalBubbleBackendSet;
    SP<Config::Values::CStringValue> m_globalSmokeBackend;
    CConfigValue<Config::STRING> m_globalSmokeBackendSet;
    SP<Config::Values::CStringValue> m_globalBurnBackend;
    CConfigValue<Config::STRING> m_globalBurnBackendSet;
    SP<Config::Values::CFloatValue> m_globalConstructionDuration;
    CConfigValue<Config::FLOAT> m_globalConstructionDurationSet;
    SP<Config::Values::CFloatValue> m_globalBurnDuration;
    CConfigValue<Config::FLOAT> m_globalBurnDurationSet;
    SP<Config::Values::CFloatValue> m_globalLiquidStrength;
    CConfigValue<Config::FLOAT> m_globalLiquidStrengthSet;
    SP<Config::Values::CFloatValue> m_globalLiquidViscosity;
    CConfigValue<Config::FLOAT> m_globalLiquidViscositySet;
    SP<Config::Values::CFloatValue> m_globalLiquidElasticity;
    CConfigValue<Config::FLOAT> m_globalLiquidElasticitySet;
    SP<Config::Values::CFloatValue> m_globalLiquidMomentum;
    CConfigValue<Config::FLOAT> m_globalLiquidMomentumSet;
    SP<Config::Values::CFloatValue> m_globalLiquidVariation;
    CConfigValue<Config::FLOAT> m_globalLiquidVariationSet;
    SP<Config::Values::CFloatValue> m_globalClothStrength;
    CConfigValue<Config::FLOAT> m_globalClothStrengthSet;
    SP<Config::Values::CFloatValue> m_globalClothSpringiness;
    CConfigValue<Config::FLOAT> m_globalClothSpringinessSet;
    SP<Config::Values::CFloatValue> m_globalClothGravity;
    CConfigValue<Config::FLOAT> m_globalClothGravitySet;
    SP<Config::Values::CFloatValue> m_globalClothFlutter;
    CConfigValue<Config::FLOAT> m_globalClothFlutterSet;
    SP<Config::Values::CFloatValue> m_globalClothShading;
    CConfigValue<Config::FLOAT> m_globalClothShadingSet;
    SP<Config::Values::CFloatValue> m_globalClothShine;
    CConfigValue<Config::FLOAT> m_globalClothShineSet;
    SP<Config::Values::CFloatValue> m_globalClothVariation;
    CConfigValue<Config::FLOAT> m_globalClothVariationSet;
    SP<Config::Values::CFloatValue> m_globalBubbleStrength;
    CConfigValue<Config::FLOAT> m_globalBubbleStrengthSet;
    SP<Config::Values::CFloatValue> m_globalBubbleMicrobubbles;
    CConfigValue<Config::FLOAT> m_globalBubbleMicrobubblesSet;
    SP<Config::Values::CFloatValue> m_globalBubbleTrail;
    CConfigValue<Config::FLOAT> m_globalBubbleTrailSet;
    SP<Config::Values::CStringValue> m_globalBubbleShape;
    CConfigValue<Config::STRING> m_globalBubbleShapeSet;
    SP<Config::Values::CFloatValue> m_globalBubbleRoundness;
    CConfigValue<Config::FLOAT> m_globalBubbleRoundnessSet;
    SP<Config::Values::CFloatValue> m_globalBubbleShapeSpeed;
    CConfigValue<Config::FLOAT> m_globalBubbleShapeSpeedSet;
    SP<Config::Values::CFloatValue> m_globalBubbleTransparency;
    CConfigValue<Config::FLOAT> m_globalBubbleTransparencySet;
    SP<Config::Values::CFloatValue> m_globalSmokeStrength;
    CConfigValue<Config::FLOAT> m_globalSmokeStrengthSet;
    SP<Config::Values::CFloatValue> m_globalSmokeTurbulence;
    CConfigValue<Config::FLOAT> m_globalSmokeTurbulenceSet;
    SP<Config::Values::CFloatValue> m_globalSmokeTrail;
    CConfigValue<Config::FLOAT> m_globalSmokeTrailSet;
    SP<Config::Values::CFloatValue> m_globalLiquidDuration;
    CConfigValue<Config::FLOAT> m_globalLiquidDurationSet;
    SP<Config::Values::CColorValue> m_globalLiquidColor;
    CConfigValue<Config::INTEGER> m_globalLiquidColorSet;
    SP<Config::Values::CStringValue> m_globalLiquidDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_globalLiquidDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_globalLiquidEdgeBounds;
    CConfigValue<Config::STRING> m_globalLiquidEdgeBoundsSet;
    SP<Config::Values::CFloatValue> m_globalLiquidEmergeDrag;
    CConfigValue<Config::FLOAT> m_globalLiquidEmergeDragSet;
    SP<Config::Values::CFloatValue> m_globalPaperDuration;
    CConfigValue<Config::FLOAT> m_globalPaperDurationSet;
    SP<Config::Values::CFloatValue> m_globalPaperCrumpliness;
    CConfigValue<Config::FLOAT> m_globalPaperCrumplinessSet;
    SP<Config::Values::CFloatValue> m_globalPaperShading;
    CConfigValue<Config::FLOAT> m_globalPaperShadingSet;
    SP<Config::Values::CFloatValue> m_globalPaperVariation;
    CConfigValue<Config::FLOAT> m_globalPaperVariationSet;
    SP<Config::Values::CFloatValue> m_globalPaperFoldDensity;
    CConfigValue<Config::FLOAT> m_globalPaperFoldDensitySet;
    SP<Config::Values::CFloatValue> m_globalPaperPaperStiffness;
    CConfigValue<Config::FLOAT> m_globalPaperPaperStiffnessSet;
    SP<Config::Values::CFloatValue> m_globalPaperCrumpleSize;
    CConfigValue<Config::FLOAT> m_globalPaperCrumpleSizeSet;
    SP<Config::Values::CStringValue> m_globalPaperCrumpleOrigin;
    CConfigValue<Config::STRING> m_globalPaperCrumpleOriginSet;
    SP<Config::Values::CStringValue> m_globalPaperForceDirection;
    CConfigValue<Config::STRING> m_globalPaperForceDirectionSet;
    SP<Config::Values::CFloatValue> m_globalPaperRotationIntensity;
    CConfigValue<Config::FLOAT> m_globalPaperRotationIntensitySet;
    SP<Config::Values::CFloatValue> m_globalPaperSettling;
    CConfigValue<Config::FLOAT> m_globalPaperSettlingSet;
    SP<Config::Values::CStringValue> m_globalPaperSimulationQuality;
    CConfigValue<Config::STRING> m_globalPaperSimulationQualitySet;
    SP<Config::Values::CFloatValue> m_globalClothDuration;
    CConfigValue<Config::FLOAT> m_globalClothDurationSet;
    SP<Config::Values::CStringValue> m_globalClothDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_globalClothDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_globalClothEdgeBounds;
    CConfigValue<Config::STRING> m_globalClothEdgeBoundsSet;
    SP<Config::Values::CFloatValue> m_globalSwarmDuration;
    CConfigValue<Config::FLOAT> m_globalSwarmDurationSet;
    SP<Config::Values::CStringValue> m_globalSwarmLoneWindowSides;
    CConfigValue<Config::STRING> m_globalSwarmLoneWindowSidesSet;
    SP<Config::Values::CFloatValue> m_globalBubbleDuration;
    CConfigValue<Config::FLOAT> m_globalBubbleDurationSet;
    SP<Config::Values::CFloatValue> m_globalSmokeDuration;
    CConfigValue<Config::FLOAT> m_globalSmokeDurationSet;
    SP<Config::Values::CStringValue> m_globalSmokeDirection;
    CConfigValue<Config::STRING> m_globalSmokeDirectionSet;
    SP<Config::Values::CStringValue> m_globalLiquidSide;
    CConfigValue<Config::STRING> m_globalLiquidSideSet;
    SP<Config::Values::CBoolValue> m_globalLiquidSplash;
    CConfigValue<Config::BOOL> m_globalLiquidSplashSet;
    SP<Config::Values::CStringValue> m_globalClothSide;
    CConfigValue<Config::STRING> m_globalClothSideSet;
    SP<Config::Values::CBoolValue> m_workspaceEnabled;
    SP<Config::Values::CStringValue> m_workspaceStyle;
    SP<Config::Values::CStringValue> m_workspaceEffect;
    SP<Config::Values::CStringValue> m_workspaceEffectParameters;
    SP<Config::Values::CFloatValue> m_workspaceEffectDuration;
    SP<Config::Values::CStringValue> m_workspaceRotationBackend;
    SP<Config::Values::CStringValue> m_workspacePlanetHopBackend;
    SP<Config::Values::CStringValue> m_workspaceCubeBackend;
    SP<Config::Values::CStringValue> m_workspaceLavaBackend;
    SP<Config::Values::CFloatValue> m_workspaceRotationDuration;
    SP<Config::Values::CStringValue> m_workspaceRotationCurve;
    SP<Config::Values::CStringValue> m_workspaceRotationGapFillStyle;
    SP<Config::Values::CColorValue> m_workspaceRotationGapFillColor;
    SP<Config::Values::CFloatValue> m_workspaceRotationGapFillBlur;
    SP<Config::Values::CBoolValue> m_workspaceRotationKeepOverlaysStatic;
    SP<Config::Values::CStringValue> m_workspacePlanetHopWindowMode;
    SP<Config::Values::CStringValue> m_workspacePlanetHopOverlayMode;
    SP<Config::Values::CStringValue> m_workspacePlanetHopPlanetLayout;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopDuration;
    SP<Config::Values::CStringValue> m_workspacePlanetHopCurve;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopLiveBoundary;
    SP<Config::Values::CIntValue> m_workspacePlanetHopSamplingQuality;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopPlanetSize;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopPlanetSeparation;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopSolarVerticalSpread;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopSolarBackgroundScale;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopPlanetCoverage;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopIndirectBrightness;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopElevation;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopFade;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopRotationEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopRotationLimit;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopStarsEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopStarDensity;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopStarParallax;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopAtmosphereEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopAtmosphereIntensity;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopAtmosphereThickness;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopLightingEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopLightDirectionX;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopLightDirectionY;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopLightDirectionZ;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopNightBrightness;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopCloudsEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopCloudCoverage;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopCloudOpacity;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopCloudSpeed;
    SP<Config::Values::CBoolValue> m_workspacePlanetHopDepthEnabled;
    SP<Config::Values::CFloatValue> m_workspacePlanetHopDepthStrength;
    SP<Config::Values::CStringValue> m_workspacePlanetHopDepthSource;
    SP<Config::Values::CStringValue> m_workspaceCubeVariant;
    SP<Config::Values::CFloatValue> m_workspaceCubeDuration;
    SP<Config::Values::CStringValue> m_workspaceCubeCurve;
    SP<Config::Values::CFloatValue> m_workspaceCubeSolidCubeTilt;
    SP<Config::Values::CFloatValue> m_workspaceCubeSolidZoom;
    SP<Config::Values::CFloatValue> m_workspaceCubeInsideOutCubeTilt;
    SP<Config::Values::CFloatValue> m_workspaceCubeInsideOutZoom;
    SP<Config::Values::CStringValue> m_workspaceLavaVariant;
    SP<Config::Values::CStringValue> m_workspaceLavaWindowBehavior;
    SP<Config::Values::CFloatValue> m_workspaceLavaViscosity;
    SP<Config::Values::CFloatValue> m_workspaceLavaCoolingRate;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustAmount;
    SP<Config::Values::CFloatValue> m_workspaceLavaGlowIntensity;
    SP<Config::Values::CFloatValue> m_workspaceLavaDetailPreservation;
    SP<Config::Values::CFloatValue> m_workspaceLavaTrailSmear;
    SP<Config::Values::CFloatValue> m_workspaceLavaEdgeDrip;
    SP<Config::Values::CFloatValue> m_workspaceLavaAshAmount;
    SP<Config::Values::CFloatValue> m_workspaceLavaCoolingFlowLeadingBulge;
    SP<Config::Values::CFloatValue> m_workspaceLavaCoolingFlowTrailingStretch;
    SP<Config::Values::CFloatValue> m_workspaceLavaCoolingFlowMoltenTurbulence;
    SP<Config::Values::CFloatValue> m_workspaceLavaBasaltFlowCrustThickness;
    SP<Config::Values::CFloatValue> m_workspaceLavaBasaltFlowFissureWidth;
    SP<Config::Values::CFloatValue> m_workspaceLavaBasaltFlowEmberVisibility;
    SP<Config::Values::CFloatValue> m_workspaceLavaBasaltFlowMassDensity;
    SP<Config::Values::CFloatValue> m_workspaceLavaPahoehoeRopeStrength;
    SP<Config::Values::CFloatValue> m_workspaceLavaPahoehoeFoldScale;
    SP<Config::Values::CFloatValue> m_workspaceLavaPahoehoeRippleSpeed;
    SP<Config::Values::CFloatValue> m_workspaceLavaPahoehoeSurfaceRoll;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesPlateSize;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesPlateRigidity;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesSeamGlow;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesPlateDrift;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesPlateCompression;
    SP<Config::Values::CFloatValue> m_workspaceLavaCrustPlatesSubmeltVisibility;
    SP<Config::Values::CStringValue> m_wallpaperEffect;
    SP<Config::Values::CStringValue> m_wallpaperEffectParameters;
    SP<Config::Values::CIntValue> m_wallpaperEffectDuration;
    SP<Config::Values::CStringValue> m_wallpaperSourceNamespace;
    SP<Config::Values::CBoolValue> m_enabled;
    SP<Config::Values::CBoolValue> m_duringWorkspaceSwitch;
    SP<Config::Values::CStringValue> m_style;
    SP<Config::Values::CStringValue> m_openEffect;
    SP<Config::Values::CStringValue> m_closeEffect;
    SP<Config::Values::CStringValue> m_openEffectParameters;
    SP<Config::Values::CStringValue> m_closeEffectParameters;
    SP<Config::Values::CFloatValue> m_openEffectDuration;
    SP<Config::Values::CFloatValue> m_closeEffectDuration;
    SP<Config::Values::CStringValue> m_moveEffect;
    SP<Config::Values::CStringValue> m_moveEffectParameters;
    SP<Config::Values::CFloatValue> m_moveEffectDuration;
    SP<Config::Values::CStringValue> m_resizeEffect;
    SP<Config::Values::CStringValue> m_resizeEffectParameters;
    SP<Config::Values::CFloatValue> m_resizeEffectDuration;
    SP<Config::Values::CStringValue> m_liquidOpenBackend;
    CConfigValue<Config::STRING> m_liquidOpenBackendSet;
    SP<Config::Values::CStringValue> m_liquidCloseBackend;
    CConfigValue<Config::STRING> m_liquidCloseBackendSet;
    SP<Config::Values::CStringValue> m_liquidMovementBackend;
    CConfigValue<Config::STRING> m_liquidMovementBackendSet;
    SP<Config::Values::CStringValue> m_paperOpenBackend;
    CConfigValue<Config::STRING> m_paperOpenBackendSet;
    SP<Config::Values::CStringValue> m_paperCloseBackend;
    CConfigValue<Config::STRING> m_paperCloseBackendSet;
    SP<Config::Values::CStringValue> m_clothOpenBackend;
    CConfigValue<Config::STRING> m_clothOpenBackendSet;
    SP<Config::Values::CStringValue> m_clothCloseBackend;
    CConfigValue<Config::STRING> m_clothCloseBackendSet;
    SP<Config::Values::CStringValue> m_clothMovementBackend;
    CConfigValue<Config::STRING> m_clothMovementBackendSet;
    SP<Config::Values::CStringValue> m_bubbleOpenBackend;
    CConfigValue<Config::STRING> m_bubbleOpenBackendSet;
    SP<Config::Values::CStringValue> m_bubbleCloseBackend;
    CConfigValue<Config::STRING> m_bubbleCloseBackendSet;
    SP<Config::Values::CStringValue> m_bubbleMovementBackend;
    CConfigValue<Config::STRING> m_bubbleMovementBackendSet;
    SP<Config::Values::CStringValue> m_smokeOpenBackend;
    CConfigValue<Config::STRING> m_smokeOpenBackendSet;
    SP<Config::Values::CStringValue> m_smokeCloseBackend;
    CConfigValue<Config::STRING> m_smokeCloseBackendSet;
    SP<Config::Values::CStringValue> m_smokeMovementBackend;
    CConfigValue<Config::STRING> m_smokeMovementBackendSet;
    SP<Config::Values::CStringValue> m_burnOpenBackend;
    CConfigValue<Config::STRING> m_burnOpenBackendSet;
    SP<Config::Values::CStringValue> m_burnCloseBackend;
    CConfigValue<Config::STRING> m_burnCloseBackendSet;
    SP<Config::Values::CStringValue> m_burnMovementBackend;
    CConfigValue<Config::STRING> m_burnMovementBackendSet;
    SP<Config::Values::CFloatValue> m_openConstructionDuration;
    CConfigValue<Config::FLOAT> m_openConstructionDurationSet;
    SP<Config::Values::CFloatValue> m_closeConstructionDuration;
    CConfigValue<Config::FLOAT> m_closeConstructionDurationSet;
    SP<Config::Values::CFloatValue> m_constructionWorkerSize;
    SP<Config::Values::CFloatValue> m_burnVariation;
    SP<Config::Values::CFloatValue> m_burnFragmentDensity;
    SP<Config::Values::CFloatValue> m_burnEmberDensity;
    SP<Config::Values::CFloatValue> m_burnWindDirection;
    SP<Config::Values::CFloatValue> m_burnWindStrength;
    SP<Config::Values::CFloatValue> m_burnGravityStrength;
    SP<Config::Values::CFloatValue> m_burnScorchLifetime;
    SP<Config::Values::CFloatValue> m_burnHealingDuration;
    SP<Config::Values::CFloatValue> m_burnMovementSmokeDensity;
    SP<Config::Values::CFloatValue> m_openBurnDuration;
    CConfigValue<Config::FLOAT> m_openBurnDurationSet;
    SP<Config::Values::CFloatValue> m_closeBurnDuration;
    CConfigValue<Config::FLOAT> m_closeBurnDurationSet;
    SP<Config::Values::CStringValue> m_burnClosingStyle;
    SP<Config::Values::CStringValue> m_burnDebrisDirection;
    SP<Config::Values::CFloatValue> m_burnCurlIntensity;
    SP<Config::Values::CFloatValue> m_paperStiffness;
    CConfigValue<Config::FLOAT> m_paperStiffnessSet;
    SP<Config::Values::CFloatValue> m_paperInertia;
    SP<Config::Values::CFloatValue> m_paperSettleDamping;
    CConfigValue<Config::FLOAT> m_paperSettleDampingSet;
    SP<Config::Values::CStringValue> m_paperMoveStyle;
    SP<Config::Values::CFloatValue> m_paperFlutterAirResistance;
    SP<Config::Values::CFloatValue> m_paperFlutterIntensity;
    SP<Config::Values::CFloatValue> m_paperFlutterFrequency;
    SP<Config::Values::CFloatValue> m_paperFlutterLift;
    SP<Config::Values::CFloatValue> m_paperFlutterTorsion;
    SP<Config::Values::CFloatValue> m_paperGlideFriction;
    SP<Config::Values::CFloatValue> m_paperGlideCornerLift;
    SP<Config::Values::CFloatValue> m_paperGlideEdgeCurl;
    SP<Config::Values::CFloatValue> m_paperGlideShadowSeparation;
    SP<Config::Values::CFloatValue> m_paperResizeFoldIntensity;
    SP<Config::Values::CFloatValue> m_paperResizeCurlIntensity;
    SP<Config::Values::CFloatValue> m_paperResizeCreaseDensity;
    SP<Config::Values::CStringValue> m_swarmSprite;
    SP<Config::Values::CIntValue> m_swarmCount;
    SP<Config::Values::CFloatValue> m_swarmSpeed;
    SP<Config::Values::CFloatValue> m_swarmStagger;
    SP<Config::Values::CFloatValue> m_swarmCohesion;
    SP<Config::Values::CFloatValue> m_swarmSeparation;
    SP<Config::Values::CFloatValue> m_swarmAgility;
    SP<Config::Values::CFloatValue> m_swarmSettling;
    SP<Config::Values::CFloatValue> m_swarmWander;
    SP<Config::Values::CFloatValue> m_swarmVariation;
    SP<Config::Values::CColorValue> m_smokeColor;
    SP<Config::Values::CFloatValue> m_smokeDensity;
    SP<Config::Values::CFloatValue> m_smokeVariation;
    SP<Config::Values::CBoolValue> m_movementEnabled;
    SP<Config::Values::CBoolValue> m_workspaceMovement;
    SP<Config::Values::CStringValue> m_movementConstructionVariant;
    SP<Config::Values::CFloatValue> m_movementLiquidStrength;
    CConfigValue<Config::FLOAT> m_movementLiquidStrengthSet;
    SP<Config::Values::CFloatValue> m_viscosity;
    CConfigValue<Config::FLOAT> m_viscositySet;
    SP<Config::Values::CFloatValue> m_elasticity;
    CConfigValue<Config::FLOAT> m_elasticitySet;
    SP<Config::Values::CFloatValue> m_momentum;
    CConfigValue<Config::FLOAT> m_momentumSet;
    SP<Config::Values::CFloatValue> m_variation;
    CConfigValue<Config::FLOAT> m_variationSet;
    SP<Config::Values::CFloatValue> m_movementClothStrength;
    CConfigValue<Config::FLOAT> m_movementClothStrengthSet;
    SP<Config::Values::CFloatValue> m_movementClothSpringiness;
    CConfigValue<Config::FLOAT> m_movementClothSpringinessSet;
    SP<Config::Values::CFloatValue> m_movementClothGravity;
    CConfigValue<Config::FLOAT> m_movementClothGravitySet;
    SP<Config::Values::CFloatValue> m_movementClothFlutter;
    CConfigValue<Config::FLOAT> m_movementClothFlutterSet;
    SP<Config::Values::CFloatValue> m_movementClothShading;
    CConfigValue<Config::FLOAT> m_movementClothShadingSet;
    SP<Config::Values::CFloatValue> m_movementClothShine;
    CConfigValue<Config::FLOAT> m_movementClothShineSet;
    SP<Config::Values::CFloatValue> m_movementClothVariation;
    CConfigValue<Config::FLOAT> m_movementClothVariationSet;
    SP<Config::Values::CFloatValue> m_movementBubbleStrength;
    CConfigValue<Config::FLOAT> m_movementBubbleStrengthSet;
    SP<Config::Values::CFloatValue> m_movementBubbleMicrobubbles;
    CConfigValue<Config::FLOAT> m_movementBubbleMicrobubblesSet;
    SP<Config::Values::CFloatValue> m_movementBubbleTrail;
    CConfigValue<Config::FLOAT> m_movementBubbleTrailSet;
    SP<Config::Values::CStringValue> m_movementBubbleShape;
    CConfigValue<Config::STRING> m_movementBubbleShapeSet;
    SP<Config::Values::CFloatValue> m_movementBubbleRoundness;
    CConfigValue<Config::FLOAT> m_movementBubbleRoundnessSet;
    SP<Config::Values::CFloatValue> m_movementBubbleShapeSpeed;
    CConfigValue<Config::FLOAT> m_movementBubbleShapeSpeedSet;
    SP<Config::Values::CFloatValue> m_movementBubbleTransparency;
    CConfigValue<Config::FLOAT> m_movementBubbleTransparencySet;
    SP<Config::Values::CFloatValue> m_movementSmokeStrength;
    CConfigValue<Config::FLOAT> m_movementSmokeStrengthSet;
    SP<Config::Values::CFloatValue> m_movementSmokeTurbulence;
    CConfigValue<Config::FLOAT> m_movementSmokeTurbulenceSet;
    SP<Config::Values::CFloatValue> m_movementSmokeTrail;
    CConfigValue<Config::FLOAT> m_movementSmokeTrailSet;
    SP<Config::Values::CFloatValue> m_movementSmokeDragFollow;
    SP<Config::Values::CFloatValue> m_movementSmokeTrailLength;
    SP<Config::Values::CFloatValue> m_movementSmokeTrailLifetime;
    SP<Config::Values::CFloatValue> m_movementSmokeTrailThickness;
    SP<Config::Values::CFloatValue> m_movementSmokeReform;
    SP<Config::Values::CFloatValue> m_movementSmokeSettleSpeed;
    SP<Config::Values::CFloatValue> m_movementSmokeMass;
    SP<Config::Values::CFloatValue> m_movementSmokeRoundness;
    SP<Config::Values::CBoolValue> m_openEnabled;
    SP<Config::Values::CFloatValue> m_openLiquidDuration;
    CConfigValue<Config::FLOAT> m_openLiquidDurationSet;
    SP<Config::Values::CFloatValue> m_openLiquidStrength;
    CConfigValue<Config::FLOAT> m_openLiquidStrengthSet;
    SP<Config::Values::CColorValue> m_openLiquidColor;
    CConfigValue<Config::INTEGER> m_openLiquidColorSet;
    SP<Config::Values::CStringValue> m_openDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_openDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_edgeBounds;
    CConfigValue<Config::STRING> m_edgeBoundsSet;
    SP<Config::Values::CFloatValue> m_emergeDrag;
    CConfigValue<Config::FLOAT> m_emergeDragSet;
    SP<Config::Values::CFloatValue> m_openElasticity;
    CConfigValue<Config::FLOAT> m_openElasticitySet;
    SP<Config::Values::CFloatValue> m_openMomentum;
    CConfigValue<Config::FLOAT> m_openMomentumSet;
    SP<Config::Values::CFloatValue> m_openPaperDuration;
    CConfigValue<Config::FLOAT> m_openPaperDurationSet;
    SP<Config::Values::CFloatValue> m_openPaperCrumpliness;
    CConfigValue<Config::FLOAT> m_openPaperCrumplinessSet;
    SP<Config::Values::CFloatValue> m_openPaperShading;
    CConfigValue<Config::FLOAT> m_openPaperShadingSet;
    SP<Config::Values::CFloatValue> m_openPaperVariation;
    CConfigValue<Config::FLOAT> m_openPaperVariationSet;
    SP<Config::Values::CFloatValue> m_openPaperFoldDensity;
    CConfigValue<Config::FLOAT> m_openPaperFoldDensitySet;
    SP<Config::Values::CFloatValue> m_openPaperStiffness;
    CConfigValue<Config::FLOAT> m_openPaperStiffnessSet;
    SP<Config::Values::CFloatValue> m_openPaperCrumpleSize;
    CConfigValue<Config::FLOAT> m_openPaperCrumpleSizeSet;
    SP<Config::Values::CStringValue> m_openPaperCrumpleOrigin;
    CConfigValue<Config::STRING> m_openPaperCrumpleOriginSet;
    SP<Config::Values::CStringValue> m_openPaperForceDirection;
    CConfigValue<Config::STRING> m_openPaperForceDirectionSet;
    SP<Config::Values::CFloatValue> m_openPaperRotationIntensity;
    CConfigValue<Config::FLOAT> m_openPaperRotationIntensitySet;
    SP<Config::Values::CFloatValue> m_openPaperUnfoldTension;
    SP<Config::Values::CFloatValue> m_openPaperSettling;
    CConfigValue<Config::FLOAT> m_openPaperSettlingSet;
    SP<Config::Values::CFloatValue> m_openPaperCreasePersistence;
    SP<Config::Values::CStringValue> m_openPaperSimulationQuality;
    CConfigValue<Config::STRING> m_openPaperSimulationQualitySet;
    SP<Config::Values::CFloatValue> m_openClothDuration;
    CConfigValue<Config::FLOAT> m_openClothDurationSet;
    SP<Config::Values::CStringValue> m_openClothDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_openClothDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_openClothEdgeBounds;
    CConfigValue<Config::STRING> m_openClothEdgeBoundsSet;
    SP<Config::Values::CFloatValue> m_openClothFlutter;
    CConfigValue<Config::FLOAT> m_openClothFlutterSet;
    SP<Config::Values::CFloatValue> m_openClothShading;
    CConfigValue<Config::FLOAT> m_openClothShadingSet;
    SP<Config::Values::CFloatValue> m_openClothShine;
    CConfigValue<Config::FLOAT> m_openClothShineSet;
    SP<Config::Values::CFloatValue> m_openClothVariation;
    CConfigValue<Config::FLOAT> m_openClothVariationSet;
    SP<Config::Values::CFloatValue> m_openSwarmDuration;
    CConfigValue<Config::FLOAT> m_openSwarmDurationSet;
    SP<Config::Values::CStringValue> m_openSwarmLoneWindowSides;
    CConfigValue<Config::STRING> m_openSwarmLoneWindowSidesSet;
    SP<Config::Values::CFloatValue> m_openBubbleDuration;
    CConfigValue<Config::FLOAT> m_openBubbleDurationSet;
    SP<Config::Values::CIntValue> m_openBubbleCount;
    SP<Config::Values::CFloatValue> m_openBubbleBirthRate;
    SP<Config::Values::CFloatValue> m_openBubbleSizeVariation;
    SP<Config::Values::CFloatValue> m_openBubbleGrowthVariation;
    SP<Config::Values::CFloatValue> m_openBubbleInteraction;
    SP<Config::Values::CFloatValue> m_openBubbleDamping;
    SP<Config::Values::CFloatValue> m_openBubbleBuoyancy;
    SP<Config::Values::CFloatValue> m_openBubbleLinger;
    SP<Config::Values::CFloatValue> m_openSmokeDuration;
    CConfigValue<Config::FLOAT> m_openSmokeDurationSet;
    SP<Config::Values::CFloatValue> m_openSmokeTurbulence;
    CConfigValue<Config::FLOAT> m_openSmokeTurbulenceSet;
    SP<Config::Values::CStringValue> m_openSmokeDirection;
    CConfigValue<Config::STRING> m_openSmokeDirectionSet;
    SP<Config::Values::CBoolValue> m_closeEnabled;
    SP<Config::Values::CFloatValue> m_closeLiquidDuration;
    CConfigValue<Config::FLOAT> m_closeLiquidDurationSet;
    SP<Config::Values::CFloatValue> m_closeLiquidStrength;
    CConfigValue<Config::FLOAT> m_closeLiquidStrengthSet;
    SP<Config::Values::CColorValue> m_closeLiquidColor;
    CConfigValue<Config::INTEGER> m_closeLiquidColorSet;
    SP<Config::Values::CStringValue> m_closeDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_closeDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_closeSide;
    CConfigValue<Config::STRING> m_closeSideSet;
    SP<Config::Values::CStringValue> m_closeEdgeBounds;
    CConfigValue<Config::STRING> m_closeEdgeBoundsSet;
    SP<Config::Values::CBoolValue> m_closeSplash;
    CConfigValue<Config::BOOL> m_closeSplashSet;
    SP<Config::Values::CFloatValue> m_closeElasticity;
    CConfigValue<Config::FLOAT> m_closeElasticitySet;
    SP<Config::Values::CFloatValue> m_closeMomentum;
    CConfigValue<Config::FLOAT> m_closeMomentumSet;
    SP<Config::Values::CFloatValue> m_closePaperDuration;
    CConfigValue<Config::FLOAT> m_closePaperDurationSet;
    SP<Config::Values::CFloatValue> m_closePaperCrumpliness;
    CConfigValue<Config::FLOAT> m_closePaperCrumplinessSet;
    SP<Config::Values::CFloatValue> m_closePaperShading;
    CConfigValue<Config::FLOAT> m_closePaperShadingSet;
    SP<Config::Values::CFloatValue> m_closePaperVariation;
    CConfigValue<Config::FLOAT> m_closePaperVariationSet;
    SP<Config::Values::CFloatValue> m_closePaperFoldDensity;
    CConfigValue<Config::FLOAT> m_closePaperFoldDensitySet;
    SP<Config::Values::CFloatValue> m_closePaperStiffness;
    CConfigValue<Config::FLOAT> m_closePaperStiffnessSet;
    SP<Config::Values::CFloatValue> m_closePaperCrumpleSize;
    CConfigValue<Config::FLOAT> m_closePaperCrumpleSizeSet;
    SP<Config::Values::CStringValue> m_closePaperCrumpleOrigin;
    CConfigValue<Config::STRING> m_closePaperCrumpleOriginSet;
    SP<Config::Values::CStringValue> m_closePaperForceDirection;
    CConfigValue<Config::STRING> m_closePaperForceDirectionSet;
    SP<Config::Values::CFloatValue> m_closePaperRotationIntensity;
    CConfigValue<Config::FLOAT> m_closePaperRotationIntensitySet;
    SP<Config::Values::CFloatValue> m_closePaperSettling;
    CConfigValue<Config::FLOAT> m_closePaperSettlingSet;
    SP<Config::Values::CStringValue> m_closePaperSimulationQuality;
    CConfigValue<Config::STRING> m_closePaperSimulationQualitySet;
    SP<Config::Values::CFloatValue> m_closeClothDuration;
    CConfigValue<Config::FLOAT> m_closeClothDurationSet;
    SP<Config::Values::CStringValue> m_closeClothDefaultAnimationEdge;
    CConfigValue<Config::STRING> m_closeClothDefaultAnimationEdgeSet;
    SP<Config::Values::CStringValue> m_closeClothSide;
    CConfigValue<Config::STRING> m_closeClothSideSet;
    SP<Config::Values::CStringValue> m_closeClothEdgeBounds;
    CConfigValue<Config::STRING> m_closeClothEdgeBoundsSet;
    SP<Config::Values::CFloatValue> m_closeClothFlutter;
    CConfigValue<Config::FLOAT> m_closeClothFlutterSet;
    SP<Config::Values::CFloatValue> m_closeClothShading;
    CConfigValue<Config::FLOAT> m_closeClothShadingSet;
    SP<Config::Values::CFloatValue> m_closeClothShine;
    CConfigValue<Config::FLOAT> m_closeClothShineSet;
    SP<Config::Values::CFloatValue> m_closeClothVariation;
    CConfigValue<Config::FLOAT> m_closeClothVariationSet;
    SP<Config::Values::CFloatValue> m_closeSwarmDuration;
    CConfigValue<Config::FLOAT> m_closeSwarmDurationSet;
    SP<Config::Values::CStringValue> m_closeSwarmLoneWindowSides;
    CConfigValue<Config::STRING> m_closeSwarmLoneWindowSidesSet;
    SP<Config::Values::CFloatValue> m_closeBubbleDuration;
    CConfigValue<Config::FLOAT> m_closeBubbleDurationSet;
    SP<Config::Values::CFloatValue> m_closeSmokeDuration;
    CConfigValue<Config::FLOAT> m_closeSmokeDurationSet;
    SP<Config::Values::CFloatValue> m_closeSmokeTurbulence;
    CConfigValue<Config::FLOAT> m_closeSmokeTurbulenceSet;
    SP<Config::Values::CStringValue> m_closeSmokeDirection;
    CConfigValue<Config::STRING> m_closeSmokeDirectionSet;
    SP<Config::Values::CStringValue> m_movementSwarmSprite;
    CConfigValue<Config::STRING> m_movementSwarmSpriteSet;
    SP<Config::Values::CIntValue> m_movementSwarmCount;
    CConfigValue<Config::INTEGER> m_movementSwarmCountSet;
    SP<Config::Values::CFloatValue> m_movementSwarmSpeed;
    CConfigValue<Config::FLOAT> m_movementSwarmSpeedSet;
    SP<Config::Values::CFloatValue> m_movementSwarmStagger;
    CConfigValue<Config::FLOAT> m_movementSwarmStaggerSet;
    SP<Config::Values::CFloatValue> m_movementSwarmCohesion;
    CConfigValue<Config::FLOAT> m_movementSwarmCohesionSet;
    SP<Config::Values::CFloatValue> m_movementSwarmSeparation;
    CConfigValue<Config::FLOAT> m_movementSwarmSeparationSet;
    SP<Config::Values::CFloatValue> m_movementSwarmAgility;
    CConfigValue<Config::FLOAT> m_movementSwarmAgilitySet;
    SP<Config::Values::CFloatValue> m_movementSwarmSettling;
    CConfigValue<Config::FLOAT> m_movementSwarmSettlingSet;
    SP<Config::Values::CFloatValue> m_movementSwarmWander;
    CConfigValue<Config::FLOAT> m_movementSwarmWanderSet;
    SP<Config::Values::CFloatValue> m_movementSwarmVariation;
    CConfigValue<Config::FLOAT> m_movementSwarmVariationSet;
    SP<Config::Values::CStringValue> m_openSwarmSprite;
    CConfigValue<Config::STRING> m_openSwarmSpriteSet;
    SP<Config::Values::CIntValue> m_openSwarmCount;
    CConfigValue<Config::INTEGER> m_openSwarmCountSet;
    SP<Config::Values::CFloatValue> m_openSwarmSpeed;
    CConfigValue<Config::FLOAT> m_openSwarmSpeedSet;
    SP<Config::Values::CFloatValue> m_openSwarmStagger;
    CConfigValue<Config::FLOAT> m_openSwarmStaggerSet;
    SP<Config::Values::CFloatValue> m_openSwarmCohesion;
    CConfigValue<Config::FLOAT> m_openSwarmCohesionSet;
    SP<Config::Values::CFloatValue> m_openSwarmSeparation;
    CConfigValue<Config::FLOAT> m_openSwarmSeparationSet;
    SP<Config::Values::CFloatValue> m_openSwarmAgility;
    CConfigValue<Config::FLOAT> m_openSwarmAgilitySet;
    SP<Config::Values::CFloatValue> m_openSwarmSettling;
    CConfigValue<Config::FLOAT> m_openSwarmSettlingSet;
    SP<Config::Values::CFloatValue> m_openSwarmWander;
    CConfigValue<Config::FLOAT> m_openSwarmWanderSet;
    SP<Config::Values::CFloatValue> m_openSwarmVariation;
    CConfigValue<Config::FLOAT> m_openSwarmVariationSet;
    SP<Config::Values::CStringValue> m_closeSwarmSprite;
    CConfigValue<Config::STRING> m_closeSwarmSpriteSet;
    SP<Config::Values::CIntValue> m_closeSwarmCount;
    CConfigValue<Config::INTEGER> m_closeSwarmCountSet;
    SP<Config::Values::CFloatValue> m_closeSwarmSpeed;
    CConfigValue<Config::FLOAT> m_closeSwarmSpeedSet;
    SP<Config::Values::CFloatValue> m_closeSwarmStagger;
    CConfigValue<Config::FLOAT> m_closeSwarmStaggerSet;
    SP<Config::Values::CFloatValue> m_closeSwarmCohesion;
    CConfigValue<Config::FLOAT> m_closeSwarmCohesionSet;
    SP<Config::Values::CFloatValue> m_closeSwarmSeparation;
    CConfigValue<Config::FLOAT> m_closeSwarmSeparationSet;
    SP<Config::Values::CFloatValue> m_closeSwarmAgility;
    CConfigValue<Config::FLOAT> m_closeSwarmAgilitySet;
    SP<Config::Values::CFloatValue> m_closeSwarmSettling;
    CConfigValue<Config::FLOAT> m_closeSwarmSettlingSet;
    SP<Config::Values::CFloatValue> m_closeSwarmWander;
    CConfigValue<Config::FLOAT> m_closeSwarmWanderSet;
    SP<Config::Values::CFloatValue> m_closeSwarmVariation;
    CConfigValue<Config::FLOAT> m_closeSwarmVariationSet;
};

// NOLINTNEXTLINE(readability-function-cognitive-complexity): Schema-generated registration keeps each value and validator together.
inline void registerConfigValues(HANDLE handle, SConfigValues& values) {
    values.m_globalLiquidBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:liquid:backend", "Shared liquid backend setting.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:liquid:backend must be one of: native, package"));
        },});
    values.m_globalPaperBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:paper:backend", "Shared paper backend setting.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:paper:backend must be one of: native, package"));
        },});
    values.m_globalClothBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:cloth:backend", "Shared cloth backend setting.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:cloth:backend must be one of: native, package"));
        },});
    values.m_globalBubbleBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:bubble:backend", "Shared bubble backend setting.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:bubble:backend must be one of: native, package"));
        },});
    values.m_globalSmokeBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:smoke:backend", "Shared smoke backend setting.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:smoke:backend must be one of: native, package"));
        },});
    values.m_globalBurnBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:burn:backend", "Shared burn backend setting.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:burn:backend must be one of: native, package"));
        },});
    values.m_globalConstructionDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:construction:duration", "Shared construction duration setting.", 620.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalBurnDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:duration", "Shared burn duration setting.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalLiquidStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:strength", "Shared liquid strength setting.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_globalLiquidViscosity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:viscosity", "Shared liquid viscosity setting.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalLiquidElasticity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:elasticity", "Shared liquid elasticity setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalLiquidMomentum = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:momentum", "Shared liquid momentum setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalLiquidVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:variation", "Shared liquid variation setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalClothStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:strength", "Shared cloth strength setting.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_globalClothSpringiness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:springiness", "Shared cloth springiness setting.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalClothGravity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:gravity", "Shared cloth gravity setting.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_globalClothFlutter = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:flutter", "Shared cloth flutter setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalClothShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:shading", "Shared cloth shading setting.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalClothShine = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:shine", "Shared cloth shine setting.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalClothVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:variation", "Shared cloth variation setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalBubbleStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:strength", "Shared bubble strength setting.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_globalBubbleMicrobubbles = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:microbubbles", "Shared bubble microbubbles setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalBubbleTrail = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:trail", "Shared bubble trail setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalBubbleShape = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:bubble:shape", "Shared bubble shape setting.", "pillow",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "pillow" || value == "ellipse" || value == "circle") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:bubble:shape must be one of: pillow, ellipse, circle"));
        },});
    values.m_globalBubbleRoundness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:roundness", "Shared bubble roundness setting.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalBubbleShapeSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:shape_speed", "Shared bubble shape speed setting.", 1200.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_globalBubbleTransparency = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:transparency", "Shared bubble transparency setting.", 0.88F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalSmokeStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:strength", "Shared smoke strength setting.", 0.85F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_globalSmokeTurbulence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:turbulence", "Shared smoke turbulence setting.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalSmokeTrail = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:trail", "Shared smoke trail setting.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalLiquidDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:duration", "Shared liquid duration setting.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalLiquidColor = makeShared<Config::Values::CColorValue>("plugin:hyprimate:window:options:liquid:color", "Shared liquid color setting.", 0xff000000);
    values.m_globalLiquidDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:liquid:default_animation_edge", "Shared liquid default animation edge setting.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:liquid:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_globalLiquidEdgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:liquid:edge_bounds", "Shared liquid edge bounds setting.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:liquid:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_globalLiquidEmergeDrag = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:liquid:emerge_drag", "Shared liquid emerge drag setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:duration", "Shared paper duration setting.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalPaperCrumpliness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:crumpliness", "Shared paper crumpliness setting.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:shading", "Shared paper shading setting.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:variation", "Shared paper variation setting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperFoldDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:fold_density", "Shared paper fold density setting.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperPaperStiffness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:paper_stiffness", "Shared paper paper stiffness setting.", 0.72F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperCrumpleSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:crumple_size", "Shared paper crumple size setting.", 0.18F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 0.45F});
    values.m_globalPaperCrumpleOrigin = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:paper:crumple_origin", "Shared paper crumple origin setting.", "center",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "center" || value == "random" || value == "cursor" || value == "left" || value == "right" || value == "top" || value == "bottom") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:paper:crumple_origin must be one of: center, random, cursor, left, right, top, bottom"));
        },});
    values.m_globalPaperForceDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:paper:force_direction", "Shared paper force direction setting.", "inward",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inward" || value == "directional" || value == "rotational") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:paper:force_direction must be one of: inward, directional, rotational"));
        },});
    values.m_globalPaperRotationIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:rotation_intensity", "Shared paper rotation intensity setting.", 0.22F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:settling", "Shared paper settling setting.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_globalPaperSimulationQuality = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:paper:simulation_quality", "Shared paper simulation quality setting.", "adaptive",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "adaptive" || value == "low" || value == "medium" || value == "high") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:paper:simulation_quality must be one of: adaptive, low, medium, high"));
        },});
    values.m_globalClothDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:cloth:duration", "Shared cloth duration setting.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalClothDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:cloth:default_animation_edge", "Shared cloth default animation edge setting.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:cloth:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_globalClothEdgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:cloth:edge_bounds", "Shared cloth edge bounds setting.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:cloth:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_globalSwarmDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:duration", "Shared swarm duration setting.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalSwarmLoneWindowSides = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:swarm:lone_window_sides", "Shared swarm lone window sides setting.", "all",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (detail::parse_lone_window_sides(value)) {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:swarm:lone_window_sides must be a comma-separated list of: top, bottom, left, right, all"));
        },});
    values.m_globalBubbleDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:bubble:duration", "Shared bubble duration setting.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalSmokeDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:duration", "Shared smoke duration setting.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_globalSmokeDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:smoke:direction", "Shared smoke direction setting.", "inside",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inside" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:smoke:direction must be one of: inside, top, bottom, left, right"));
        },});
    values.m_globalLiquidSide = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:liquid:side", "Shared liquid side setting.", "auto",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "auto" || value == "nearest" || value == "origin" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:liquid:side must be one of: auto, nearest, origin, top, bottom, left, right"));
        },});
    values.m_globalLiquidSplash = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:options:liquid:splash", "Shared liquid splash setting.", true);
    values.m_globalClothSide = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:cloth:side", "Shared cloth side setting.", "auto",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "auto" || value == "nearest" || value == "origin" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:cloth:side must be one of: auto, nearest, origin, top, bottom, left, right"));
        },});
    values.m_workspaceEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:enabled", "Turns workspace transition effects on or off independently of window animations.", false);
    values.m_workspaceStyle = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:style", "Chooses the workspace transition: `rotation`, `planet_hop`, `cube` or `lava`. Invalid names are rejected.", "rotation",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "rotation" || value == "planet_hop" || value == "cube" || value == "lava") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:style must be one of: rotation, planet_hop, cube, lava"));
        },});
    values.m_workspaceEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:effect", "Selects a custom shader transition using the path to its manifest. An empty string uses the selected built-in style.", "");
    values.m_workspaceEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:effect_parameters", "Changes the selected custom transition by overriding its declared shader parameters with a JSON object.", "{}");
    values.m_workspaceEffectDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:effect_duration", "Sets the custom shader transition length in milliseconds. Zero uses the selected built-in style instead.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 60000.0F});
    values.m_workspaceRotationBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:rotation:backend", "Chooses whether the rotation workspace transition uses the native renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native transition.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:rotation:backend must be one of: native, package"));
        },});
    values.m_workspacePlanetHopBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:backend", "Chooses whether the planet_hop workspace transition uses the native renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native transition.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:planet_hop:backend must be one of: native, package"));
        },});
    values.m_workspaceCubeBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:cube:backend", "Chooses whether the cube workspace transition uses the native renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native transition.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:cube:backend must be one of: native, package"));
        },});
    values.m_workspaceLavaBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:lava:backend", "Chooses whether the lava workspace transition uses the native renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native transition.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:lava:backend must be one of: native, package"));
        },});
    values.m_workspaceRotationDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:rotation:duration", "Sets how long the workspace rotation takes in milliseconds.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_workspaceRotationCurve = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:rotation:curve", "Changes the pace of rotation using an animation curve name, as defined with hl.curve. Unknown names leave the previous valid curve in place, and overshoot is limited to the rotation range.", "default");
    values.m_workspaceRotationGapFillStyle = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:rotation:gap_fill_style", "Fills the gaps during rotation: `morph` stretches the incoming wallpaper, `background` uses a solid color, `wallpaper` blends enlarged wallpaper copies, and `still` keeps the outgoing wallpaper fixed. In `still`, a different incoming wallpaper rotates in with its windows.", "still",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "morph" || value == "background" || value == "wallpaper" || value == "still") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:rotation:gap_fill_style must be one of: morph, background, wallpaper, still"));
        },});
    values.m_workspaceRotationGapFillColor = makeShared<Config::Values::CColorValue>("plugin:hyprimate:workspace:options:rotation:gap_fill_color", "Sets the color filling gaps when the `background` gap style is selected.", 0xff000000);
    values.m_workspaceRotationGapFillBlur = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:rotation:gap_fill_blur", "Blurs the enlarged wallpaper copies used to fill gaps in `wallpaper` mode. The radius is in pixels; zero disables the blur.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 64.0F});
    values.m_workspaceRotationKeepOverlaysStatic = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:rotation:keep_overlays_static", "Keeps bars, overlays, and their popups still on screen instead of rotating with the workspace.", false);
    values.m_workspacePlanetHopWindowMode = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:window_mode", "Changes how windows travel: `surface` places them on the planet, `floating` lifts them above it, and `fade` fades them during the hop.", "surface",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "surface" || value == "floating" || value == "fade") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:planet_hop:window_mode must be one of: surface, floating, fade"));
        },});
    values.m_workspacePlanetHopOverlayMode = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:overlay_mode", "Changes how bars and overlays appear: `world` places them in the scene, `hud` keeps them aligned with the screen, and `fade` fades them during the hop.", "fade",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "world" || value == "hud" || value == "fade") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:planet_hop:overlay_mode must be one of: world, hud, fade"));
        },});
    values.m_workspacePlanetHopPlanetLayout = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:planet_layout", "Chooses which workspaces appear as planets: `focused` shows only the start and destination, `monitor` shows every workspace on this monitor, `all` shows every workspace on every monitor, and `solar_system` shows them all arranged like a solar system.", "focused",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "focused" || value == "monitor" || value == "all" || value == "solar_system") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:planet_hop:planet_layout must be one of: focused, monitor, all, solar_system"));
        },});
    values.m_workspacePlanetHopDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:duration", "Sets the total journey time in milliseconds, even when skipping workspaces. Zero skips the animation.", 800.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_workspacePlanetHopCurve = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:curve", "Changes the pace of the journey using an animation curve name, as defined with hl.curve, or a Planet Hop spring name.", "linear");
    values.m_workspacePlanetHopLiveBoundary = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:live_boundary", "Changes how much of the beginning and end of the journey shows refreshed workspace content. Higher values keep it live for longer near each endpoint.", 0.22F,
        Config::Values::SFloatValueOptions{.min = 0.08F, .max = 0.35F});
    values.m_workspacePlanetHopSamplingQuality = makeShared<Config::Values::CIntValue>("plugin:hyprimate:workspace:options:planet_hop:sampling_quality", "Changes the smoothness and detail of the planets. Lower values reduce rendering work without turning off the individual visual effects.", 2,
        Config::Values::SIntValueOptions{.min = 0, .max = 2});
    values.m_workspacePlanetHopPlanetSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:planet_size", "Changes the apparent size of the planets.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 4.0F});
    values.m_workspacePlanetHopPlanetSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:planet_separation", "Changes the distance between planets, measured in planet radii.", 4.0F,
        Config::Values::SFloatValueOptions{.min = 1.0F, .max = 20.0F});
    values.m_workspacePlanetHopSolarVerticalSpread = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:solar_vertical_spread", "Changes how far apart the planets are spread vertically in the `solar_system` layout.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 2.0F});
    values.m_workspacePlanetHopSolarBackgroundScale = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:solar_background_scale", "Changes the size of other workspace planets relative to the departure and destination planets in `monitor`, `all`, and `solar_system` layouts.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.25F, .max = 1.0F});
    values.m_workspacePlanetHopPlanetCoverage = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:planet_coverage", "Changes how much of the planet front is occupied by the center of the desktop. Higher values give the center more room while the desktop edges still reach the planet edge.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 1.0F});
    values.m_workspacePlanetHopIndirectBrightness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:indirect_brightness", "Changes the ambient brightness of the planet.", 0.18F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopElevation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:elevation", "Changes how high floating windows and world overlays sit above the planet.", 0.2F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopFade = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:fade", "Changes how much of the hop is spent fading windows and overlays when their fade modes are selected.", 0.2F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopRotationEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:rotation_enabled", "Turns planet rotation during the hop on or off.", true);
    values.m_workspacePlanetHopRotationLimit = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:rotation_limit", "Limits how far the planet can rotate, in radians.", 0.35F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.14F});
    values.m_workspacePlanetHopStarsEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:stars_enabled", "Shows or hides the background stars.", true);
    values.m_workspacePlanetHopStarDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:star_density", "Changes how many stars appear in the background.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopStarParallax = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:star_parallax", "Changes how much background stars appear to move as the viewpoint travels.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 2.0F});
    values.m_workspacePlanetHopAtmosphereEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:atmosphere_enabled", "Shows or hides the glow around the planet.", true);
    values.m_workspacePlanetHopAtmosphereIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:atmosphere_intensity", "Changes the brightness of the glow around the planet.", 0.3F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopAtmosphereThickness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:atmosphere_thickness", "Changes the thickness of the glow around the planet relative to its radius.", 0.035F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopLightingEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:lighting_enabled", "Turns directional lighting on the planet on or off.", true);
    values.m_workspacePlanetHopLightDirectionX = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:light_direction_x", "Changes the horizontal direction of the light shining on the planet.", -0.6F,
        Config::Values::SFloatValueOptions{.min = -1.0F, .max = 1.0F});
    values.m_workspacePlanetHopLightDirectionY = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:light_direction_y", "Changes the vertical direction of the light shining on the planet.", -0.3F,
        Config::Values::SFloatValueOptions{.min = -1.0F, .max = 1.0F});
    values.m_workspacePlanetHopLightDirectionZ = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:light_direction_z", "Changes the front-to-back direction of the light shining on the planet.", 1.0F,
        Config::Values::SFloatValueOptions{.min = -1.0F, .max = 1.0F});
    values.m_workspacePlanetHopNightBrightness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:night_brightness", "Changes the brightness of the unlit side of the planet.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopCloudsEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:clouds_enabled", "Shows or hides clouds over the planet.", true);
    values.m_workspacePlanetHopCloudCoverage = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:cloud_coverage", "Changes how much of the planet is covered by clouds.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopCloudOpacity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:cloud_opacity", "Changes how solid or transparent the clouds look.", 0.18F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopCloudSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:cloud_speed", "Changes the speed of cloud drift in radians per second.", 0.025F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspacePlanetHopDepthEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:workspace:options:planet_hop:depth_enabled", "Turns the raised and recessed appearance of the planet surface on or off.", true);
    values.m_workspacePlanetHopDepthStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:planet_hop:depth_strength", "Changes how raised or recessed the planet surface looks, relative to the planet radius. At zero the surface has no relief.", 0.018F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 0.5F});
    values.m_workspacePlanetHopDepthSource = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:planet_hop:depth_source", "Selects a grayscale PNG image to give the planet surface raised and recessed areas. An empty path or unusable image uses generated relief; images are limited to 4096 pixels per side and 16 MiB.", "");
    values.m_workspaceCubeVariant = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:cube:variant", "Changes where workspaces appear: `solid` uses the outside faces of a cube, while `inside_out` uses the walls of a room.", "solid",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "solid" || value == "inside_out") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:cube:variant must be one of: solid, inside_out"));
        },});
    values.m_workspaceCubeDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:cube:duration", "Sets how long the cube turn takes in milliseconds. Zero skips the transition.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_workspaceCubeCurve = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:cube:curve", "Changes the pace of the turn using an animation curve name, as defined with hl.curve. An unknown name keeps the previous valid curve, or uses the default if none was valid.", "default");
    values.m_workspaceCubeSolidCubeTilt = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:cube:solid:cube_tilt", "Tilts the cube halfway through the turn, in degrees. Positive values tip the workspace face up; zero keeps it level.", 0.0F,
        Config::Values::SFloatValueOptions{.min = -20.0F, .max = 20.0F});
    values.m_workspaceCubeSolidZoom = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:cube:solid:zoom", "Pulls the viewpoint back during the middle of the turn, measured in workspace widths.", 0.25F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceCubeInsideOutCubeTilt = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:cube:inside_out:cube_tilt", "Tilts the room halfway through the turn, in degrees. Positive values tip the workspace face up; zero keeps it level.", 0.0F,
        Config::Values::SFloatValueOptions{.min = -20.0F, .max = 20.0F});
    values.m_workspaceCubeInsideOutZoom = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:cube:inside_out:zoom", "Pulls the viewpoint back inside the room during the middle of the turn. Higher values move it closer to the maximum safe distance.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaVariant = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:lava:variant", "Chooses the lava appearance: `cooling_flow` flows and hardens, `basalt_flow` forms dark cracked rock, `pahoehoe` makes rolling folds, and `crust_plates` makes drifting plates. Only the selected variant's settings apply.", "crust_plates",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "cooling_flow" || value == "basalt_flow" || value == "pahoehoe" || value == "crust_plates") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:lava:variant must be one of: cooling_flow, basalt_flow, pahoehoe, crust_plates"));
        },});
    values.m_workspaceLavaWindowBehavior = makeShared<Config::Values::CStringValue>("plugin:hyprimate:workspace:options:lava:window_behavior", "Changes how windows melt: `melt_with_workspace` carries them with the desktop, while `burn_up` burns away outgoing windows as the rest of the desktop melts.", "melt_with_workspace",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "melt_with_workspace" || value == "burn_up") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:workspace:options:lava:window_behavior must be one of: melt_with_workspace, burn_up"));
        },});
    values.m_workspaceLavaViscosity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:viscosity", "Makes the flowing desktop look thicker and hold together more.", 0.72F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCoolingRate = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:cooling_rate", "Changes how early the lava cools during the transition. Higher values cool it sooner.", 0.8F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustAmount = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_amount", "Changes how much cooled crust covers the glowing lava.", 0.68F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaGlowIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:glow_intensity", "Changes the brightness of hot lava between cooler areas.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaDetailPreservation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:detail_preservation", "Keeps more desktop detail recognizable through the molten lava at higher values.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaTrailSmear = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:trail_smear", "Stretches desktop details into longer streaks behind the flowing lava.", 0.35F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaEdgeDrip = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:edge_drip", "Makes the molten edge sag and drip more at higher values.", 0.15F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaAshAmount = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:ash_amount", "Adds more dark ash flecks to the cooling lava at higher values.", 0.08F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCoolingFlowLeadingBulge = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:cooling_flow:leading_bulge", "Makes the front of the flowing lava more rounded at higher values.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCoolingFlowTrailingStretch = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:cooling_flow:trailing_stretch", "Pulls the back of the flowing lava into a longer tail at higher values.", 0.4F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCoolingFlowMoltenTurbulence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:cooling_flow:molten_turbulence", "Adds more warping within the flowing lava at higher values.", 0.3F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaBasaltFlowCrustThickness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:basalt_flow:crust_thickness", "Makes the dark rock around the cracks thicker at higher values.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaBasaltFlowFissureWidth = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:basalt_flow:fissure_width", "Makes cracks in the cooled rock wider at higher values.", 0.28F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaBasaltFlowEmberVisibility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:basalt_flow:ember_visibility", "Makes hot embers in the cooled rock more visible at higher values.", 0.12F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaBasaltFlowMassDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:basalt_flow:mass_density", "Makes the flowing rock look denser and heavier at higher values.", 0.8F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaPahoehoeRopeStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:pahoehoe:rope_strength", "Makes the rope-like ridges in the lava more pronounced. At zero they are not emphasized.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaPahoehoeFoldScale = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:pahoehoe:fold_scale", "Changes the size of the rope-like lava folds.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaPahoehoeRippleSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:pahoehoe:ripple_speed", "Makes ripples travel farther along the folds during the same transition at higher values.", 0.4F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaPahoehoeSurfaceRoll = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:pahoehoe:surface_roll", "Makes the folded lava roll more at higher values.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesPlateSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:plate_size", "Changes the size of the individual cooled lava plates.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesPlateRigidity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:plate_rigidity", "Keeps the desktop image on each moving plate more rigid at higher values.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesSeamGlow = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:seam_glow", "Makes the hot seams between plates brighter at higher values.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesPlateDrift = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:plate_drift", "Lets neighboring plates move farther apart relative to each other at higher values.", 0.35F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesPlateCompression = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:plate_compression", "Presses the plates more tightly together during the flow at higher values.", 0.25F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_workspaceLavaCrustPlatesSubmeltVisibility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:workspace:options:lava:crust_plates:submelt_visibility", "Reveals more of the molten lava beneath the plates at higher values.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_wallpaperEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:wallpaper:effect", "Selects a custom wallpaper shader using the path to its manifest. An empty string keeps the normal background.", "");
    values.m_wallpaperEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:wallpaper:effect_parameters", "Changes the selected wallpaper shader by overriding its declared parameters with a JSON object.", "{}");
    values.m_wallpaperEffectDuration = makeShared<Config::Values::CIntValue>("plugin:hyprimate:wallpaper:effect_duration", "Sets how long the wallpaper effect runs in milliseconds before holding its final frame. Zero runs it continuously.", 0,
        Config::Values::SIntValueOptions{.min = 0, .max = 60000});
    values.m_wallpaperSourceNamespace = makeShared<Config::Values::CStringValue>("plugin:hyprimate:wallpaper:source_namespace", "Selects the exact background layer namespace that a wallpaper shader may use as its source. An empty string allows only the unobscured stock wallpaper.", "");
    values.m_enabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:enabled", "Turns window movement, opening and closing effects on or off.", true);
    values.m_duringWorkspaceSwitch = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:during_workspace_switch", "Shows window effects during workspace switches. When off, windows use Hyprland's normal appearance where available until the switch ends.", false);
    values.m_style = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:style", "Chooses the window animation: `liquid` flows like water, `paper` crumples, `cloth` drapes like a curtain, `swarm` scatters into little creatures, `bubble` becomes a soap bubble, `smoke` turns to smoke, `burn` burns away like a page, and `construction` has a tiny crew build the window. Construction uses its bundled package; the former `window.open.options.construction.backend`, `window.close.options.construction.backend`, and `window.movement.options.construction.backend` keys have been removed. If the package is unavailable, denied, or faults, ordinary compositor presentation remains.", "liquid",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "liquid" || value == "paper" || value == "cloth" || value == "swarm" || value == "bubble" || value == "smoke" || value == "burn" || value == "construction") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:style must be one of: liquid, paper, cloth, swarm, bubble, smoke, burn, construction"));
        },});
    values.m_openEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:effect", "Replaces the built-in opening style with a custom shader effect package. Give the path to its `effect.json`; an empty string uses `window.style`.", "");
    values.m_closeEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:effect", "Replaces the built-in closing style with a custom shader effect package. Give the path to its `effect.json`; an empty string uses `window.style`.", "");
    values.m_openEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:effect_parameters", "Changes the opening shader effect using JSON text that overrides parameters declared by its package.", "{}");
    values.m_closeEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:effect_parameters", "Changes the closing shader effect using JSON text that overrides parameters declared by its package.", "{}");
    values.m_openEffectDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:effect_duration", "Sets how long the custom opening effect lasts, in milliseconds. Zero falls back to Hyprland's own opening animation.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 60000.0F});
    values.m_closeEffectDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:effect_duration", "Sets how long the custom closing effect lasts, in milliseconds. Zero falls back to Hyprland's own closing animation.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 60000.0F});
    values.m_moveEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:move:effect", "Replaces the built-in movement style with a custom shader effect package. Give the path to its `effect.json`; an empty string uses `window.style`.", "");
    values.m_moveEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:move:effect_parameters", "Changes the movement shader effect using JSON text that overrides parameters declared by its package.", "{}");
    values.m_moveEffectDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:move:effect_duration", "Sets how long the custom movement effect settles, in milliseconds. Zero falls back to Hyprland's own movement animation.", 350.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 60000.0F});
    values.m_resizeEffect = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:resize:effect", "Replaces the built-in resize style with a custom shader effect package. Give the path to its `effect.json`; an empty string uses `window.style`.", "");
    values.m_resizeEffectParameters = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:resize:effect_parameters", "Changes the resize shader effect using JSON text that overrides parameters declared by its package.", "{}");
    values.m_resizeEffectDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:resize:effect_duration", "Sets how long the custom resize effect settles, in milliseconds. Zero falls back to Hyprland's own resize animation.", 350.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 60000.0F});
    values.m_liquidOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:liquid:backend", "Uses the bundled Liquid package by default for opening with the standard screen edge rule. Custom edge rules and unavailable packages use built-in Liquid; choose `native` to use it for all openings.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:liquid:backend must be one of: native, package"));
        },});
    values.m_liquidCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:liquid:backend", "Uses the bundled Liquid package by default for fixed closing with the standard screen edge rule. Recentered packages, custom edge rules, and unavailable packages use built-in Liquid; choose `native` to use it for all closings.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:liquid:backend must be one of: native, package"));
        },});
    values.m_liquidMovementBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:liquid:backend", "Uses the bundled Liquid package by default for translated movement, not resize alone. Choose `native` to use built-in Liquid, which is also used when the package is unavailable.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:liquid:backend must be one of: native, package"));
        },});
    values.m_paperOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:paper:backend", "Chooses whether opening uses the bundled paper effect package (`package`, the default since Paper retired under its waiver on 2026-12-09) or the native paper renderer (`native`, kept as the flag-selected fallback). A missing or faulting package falls back to the native renderer for this case only.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:paper:backend must be one of: native, package"));
        },});
    values.m_paperCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:paper:backend", "Chooses whether closing uses the bundled paper effect package (`package`, the default since Paper retired under its waiver on 2026-12-09) or the native paper renderer (`native`, kept as the flag-selected fallback). A missing or faulting package falls back to the native renderer for this case only.", "package",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:paper:backend must be one of: native, package"));
        },});
    values.m_clothOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:cloth:backend", "Chooses whether opening uses the native cloth renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:cloth:backend must be one of: native, package"));
        },});
    values.m_clothCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:cloth:backend", "Chooses whether closing uses the native cloth renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:cloth:backend must be one of: native, package"));
        },});
    values.m_clothMovementBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:cloth:backend", "Chooses whether movement uses the native cloth renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:cloth:backend must be one of: native, package"));
        },});
    values.m_bubbleOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:bubble:backend", "Chooses whether opening uses the native bubble renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:bubble:backend must be one of: native, package"));
        },});
    values.m_bubbleCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:bubble:backend", "Chooses whether closing uses the native bubble renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:bubble:backend must be one of: native, package"));
        },});
    values.m_bubbleMovementBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:bubble:backend", "Chooses whether movement uses the native bubble renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:bubble:backend must be one of: native, package"));
        },});
    values.m_smokeOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:smoke:backend", "Chooses whether opening uses the native smoke renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:smoke:backend must be one of: native, package"));
        },});
    values.m_smokeCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:smoke:backend", "Chooses whether closing uses the native smoke renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:smoke:backend must be one of: native, package"));
        },});
    values.m_smokeMovementBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:smoke:backend", "Chooses whether movement uses the native smoke renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:smoke:backend must be one of: native, package"));
        },});
    values.m_burnOpenBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:burn:backend", "Chooses whether opening uses the native burn renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:burn:backend must be one of: native, package"));
        },});
    values.m_burnCloseBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:burn:backend", "Chooses whether closing uses the native burn renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:burn:backend must be one of: native, package"));
        },});
    values.m_burnMovementBackend = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:burn:backend", "Chooses whether movement uses the native burn renderer (`native`, the default) or its bundled effect package (`package`). A missing or faulting package falls back to the native renderer for this case only.", "native",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "package") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:burn:backend must be one of: native, package"));
        },});
    values.m_openConstructionDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:construction:duration", "Sets how long the crew takes to build the opening window, in milliseconds.", 620.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeConstructionDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:construction:duration", "Sets how long the crew takes to clear the closing window and let it collapse, in milliseconds.", 850.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_constructionWorkerSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:construction:worker_size", "Changes the size of the workers relative to the window's shorter side. Zero hides the people without turning off the effect.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 2.0F});
    values.m_burnVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:variation", "Changes how unevenly the fire spreads across the window.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_burnFragmentDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:fragment_density", "Changes how many pieces break away from the burning window or wallpaper. Zero stops the pieces.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_burnEmberDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:ember_density", "Changes how many glowing embers appear. Zero turns them off.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_burnWindDirection = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:wind_direction", "Changes the direction wind carries ash and debris, in degrees clockwise from the right. 90 points down and 270 points up; wind does not steer the fire.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 360.0F});
    values.m_burnWindStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:wind_strength", "Changes wind speed in pixels per second, affecting ash and debris but not the fire's path. Light ash follows the wind more readily than paper; zero stops the wind.", 100.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1000.0F});
    values.m_burnGravityStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:gravity_strength", "Changes how quickly debris accelerates downward, in pixels per second squared. At zero, gravity does not pull it down.", 300.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1800.0F});
    values.m_burnScorchLifetime = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:scorch_lifetime", "Sets how long a fresh scorch on the wallpaper cools before it begins to heal, in seconds.", 1.4F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 10.0F});
    values.m_burnHealingDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:burn:healing_duration", "Sets how long the scorched wallpaper takes to recover after cooling, in seconds. The wallpaper file is not changed.", 1.8F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 10.0F});
    values.m_burnMovementSmokeDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:burn:smoke_density", "Changes how much smoke rises from wallpaper newly scorched by a moving window. Zero removes the smoke but leaves the damage and falling pieces visible.", 0.22F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openBurnDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:burn:duration", "Sets how long the opening takes to burn a hole that reveals the window, in milliseconds. Zero skips the plugin transition.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeBurnDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:burn:duration", "Sets how long the closing window takes to burn away, in milliseconds. Detached pieces cool separately; zero skips the plugin transition.", 1500.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_burnClosingStyle = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:burn:closing_style", "Changes how the closing window burns: `consume` burns it in place, while `curl` also bends its edges and exposed paper.", "curl",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "consume" || value == "curl") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:burn:closing_style must be one of: consume, curl"));
        },});
    values.m_burnDebrisDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:burn:debris_direction", "Changes where closing debris travels: `natural` follows forces on each piece, `fall` goes down, `rise` goes up, and `wind` follows the wind. This does not steer the fire.", "natural",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "natural" || value == "fall" || value == "rise" || value == "wind") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:burn:debris_direction must be one of: natural, fall, rise, wind"));
        },});
    values.m_burnCurlIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:burn:curl_intensity", "Changes how strongly the burning edges bend when the closing style is `curl`.", 0.8F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperStiffness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:stiffness", "How strongly the window resists bending while moving or resizing. If set, this also supplies opening and closing stiffness unless those settings override it.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperInertia = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:inertia", "How long bends keep moving after the window changes direction or size. Zero minimizes leftover motion; higher values make it linger longer.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperSettleDamping = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:settle_damping", "How quickly bends settle after the window moves or resizes. If set, this also supplies opening and closing settling unless those settings override it.", 0.8F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperMoveStyle = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:paper:move:style", "How the window moves: `flutter` lifts and ripples it, while `glide` keeps it close to the desktop.", "flutter",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "flutter" || value == "glide") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:options:paper:move:style must be one of: flutter, glide"));
        },});
    values.m_paperFlutterAirResistance = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:flutter:air_resistance", "How much moving and changing direction bend the fluttering window as if caught by air. Zero removes this effect.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperFlutterIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:flutter:intensity", "How strongly the window bends and ripples as it flutters during movement. Zero removes these bends but does not stop the window lifting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperFlutterFrequency = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:flutter:frequency", "How quickly ripples pass across the fluttering window. Higher values make them faster and closer together.", 1.2F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 4.0F});
    values.m_paperFlutterLift = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:flutter:lift", "How far the fluttering window appears to lift from the desktop, including its shadow. Zero keeps it at desktop level.", 0.3F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperFlutterTorsion = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:flutter:torsion", "How much the fluttering window twists when it accelerates or changes direction. Zero turns off twisting.", 0.4F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperGlideFriction = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:glide:friction", "How quickly bends and curls flatten while the window glides. Higher values make them settle sooner.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperGlideCornerLift = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:glide:corner_lift", "How much the corners lift when the gliding window accelerates. Zero keeps them down.", 0.25F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperGlideEdgeCurl = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:glide:edge_curl", "How much the leading edge curls as the window glides. Zero removes the curl.", 0.3F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperGlideShadowSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:move:glide:shadow_separation", "How far the shadow appears from raised edges and corners while the window glides. Zero removes the separation.", 0.2F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperResizeFoldIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:resize:fold_intensity", "How strongly the window buckles and folds as it is made smaller. Zero removes these folds.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperResizeCurlIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:resize:curl_intensity", "How strongly the window edges curl as it is made larger. Zero removes these curls.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_paperResizeCreaseDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:paper:resize:crease_density", "How close together folds appear when the window is made smaller. Lower values make broad folds; higher values make finer pleats.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmSprite = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:options:swarm:sprite", "Changes the creatures that carry the window. Use a sprite name from the sprites directory, with or without .png, or a PNG path; the image must have four columns and two rows of frames, with transparency shaping each creature.", "spider");
    values.m_swarmCount = makeShared<Config::Values::CIntValue>("plugin:hyprimate:window:options:swarm:count", "Changes how many creatures carry each window. Fewer creatures carry larger pieces.", 250,
        Config::Values::SIntValueOptions{.min = 1, .max = 400});
    values.m_swarmSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:speed", "Changes how fast the creatures travel, in pixels per second.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_swarmStagger = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:stagger", "Spreads the creatures' arrivals or departures over this many seconds in random order. Moving a window releases them over half that time; zero makes them move together.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_swarmCohesion = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:cohesion", "Changes how closely nearby creatures travel together. Zero lets each find its own way.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:separation", "Changes how much creatures avoid and bump into each other. Zero lets them pass through each other.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmAgility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:agility", "Changes how quickly creatures accelerate and turn. Higher values keep them together during faster movement; lower values let them spread out and trail farther behind.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:settling", "Changes how quickly creatures regroup and merge back into the window. Lower values make them mill about longer.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmWander = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:wander", "Changes how much creatures wander and hesitate on their way. Zero makes them follow their routes steadily.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_swarmVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:swarm:variation", "Changes how much creatures differ in speed, grip and curved paths. Zero makes them travel straight and alike.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_smokeColor = makeShared<Config::Values::CColorValue>("plugin:hyprimate:window:options:smoke:color", "Tints the smoke body and wisps while retaining some window color. The color's alpha controls tint strength rather than smoke opacity; zero alpha uses the window's colors.", 0x00000000);
    values.m_smokeDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:density", "Changes how thick and layered the smoke looks. Lower values make the body lighter and wispier; thin outer smoke remains translucent.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.25F, .max = 2.0F});
    values.m_smokeVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:options:smoke:variation", "Changes how much the smoke's shape, movement, density and wisps vary between windows and animations. Zero makes animations alike while keeping natural motion and respecting the chosen directions.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:movement:enabled", "Turns window movement effects on or off without changing opening or closing effects.", true);
    values.m_workspaceMovement = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:movement:workspace_movement", "Lets workspace slides trigger window movement effects. Turning this off does not affect ordinary movement, opening or closing.", true);
    values.m_movementConstructionVariant = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:construction:variant", "Chooses how windows move: `crew_carry` carries the whole window, `crane` lifts it, and `piece_by_piece` moves its pieces. These use workers to resize; `native` uses Hyprland's normal movement and resizing.", "crew_carry",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "native" || value == "crew_carry" || value == "crane" || value == "piece_by_piece") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:construction:variant must be one of: native, crew_carry, crane, piece_by_piece"));
        },});
    values.m_movementLiquidStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:liquid:strength", "Changes how much the window bends like liquid while moving. At zero it moves without bending.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_viscosity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:liquid:viscosity", "Changes how thick and cohesive the liquid looks as the window moves. Higher values make it resist flowing more.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_elasticity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:liquid:elasticity", "Changes how quickly the liquid window snaps back into shape. Higher values make it recover faster.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_momentum = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:liquid:momentum", "Changes how much the liquid window keeps moving after movement stops. At zero it settles without overshooting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_variation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:liquid:variation", "Changes how much the liquid motion varies between windows and movements. Zero makes the motion identical.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementClothStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:strength", "Changes how much the window bends like cloth while moving. At zero it moves without bending.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_movementClothSpringiness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:springiness", "Changes how much the curtain's top edge gathers and springs back horizontally while moving. Zero keeps the top stiff; the lower curtain remains free-flowing.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementClothGravity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:gravity", "Changes how strongly the moving cloth falls. Zero turns gravity off, and lower values let it lift more easily; opening and closing are unaffected.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_movementClothFlutter = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:flutter", "Changes the ripples caused by gusts in the cloth. Zero removes the gusts, but movement still bends the window.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementClothShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:shading", "Changes the light and shadow on the cloth folds. Zero removes the lighting.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementClothShine = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:shine", "Changes the highlights on the cloth folds. Zero removes them.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementClothVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:cloth:variation", "Changes how much the cloth motion varies between windows. Zero gives every window the same motion.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementBubbleStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:strength", "How much the moving window's bubble film lags, ripples and overshoots. At zero the window moves without deforming.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_movementBubbleMicrobubbles = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:microbubbles", "How often small bubbles form along the moving window, especially behind it and during acceleration. They can join the trail, sink back or pop; zero forms none.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementBubbleTrail = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:trail", "How much soap film trails behind a fast-moving window before breaking apart. Zero leaves no trail.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementBubbleShape = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:bubble:shape", "The shape the moving window pulls toward: `pillow` keeps straight sides with rounded corners, `ellipse` preserves the window's proportions, and `circle` makes a round disc.", "pillow",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "pillow" || value == "ellipse" || value == "circle") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:movement:options:bubble:shape must be one of: pillow, ellipse, circle"));
        },});
    values.m_movementBubbleRoundness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:roundness", "How much the moving window changes toward its bubble shape at `shape_speed`. Zero keeps it rectangular; it returns to a rectangle when stopped.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementBubbleShapeSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:shape_speed", "The window speed in pixels per second at which the bubble shape reaches its full amount. Slower movement produces less change in shape.", 1200.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_movementBubbleTransparency = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:bubble:transparency", "How transparent the window becomes in bubble form. At zero its contents stay opaque; at one only the distorted desktop and bubble highlights and colors remain visible. The window returns to normal when movement settles.", 0.88F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSmokeStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:strength", "Changes how readily a moving window unravels into smoke. At zero, movement does not transform the window; opening and closing are unaffected.", 0.85F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_movementSmokeTurbulence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:turbulence", "Changes the strength of rolling folds and curling wisps in the smoke.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSmokeTrail = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:trail", "Changes how much window-colored smoke a moving window leaves behind. Zero stops new smoke from appearing in the trail; existing wisps still fade naturally.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSmokeDragFollow = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:drag_follow", "Changes how closely the main smoke body follows the pointer while dragging. At zero it lags and coasts; at 1 it follows exactly, while the loose tail remains unaffected.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSmokeTrailLength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:trail_length", "Limits how far the smoke trail can extend beyond the main body, in pixels. Zero chooses the distance automatically.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 2400.0F});
    values.m_movementSmokeTrailLifetime = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:trail_lifetime", "Sets how long trail smoke lasts, in milliseconds. Zero chooses a lifetime based on the trail amount; positive values below 100 milliseconds are treated as 100.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 4000.0F});
    values.m_movementSmokeTrailThickness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:trail_thickness", "Changes the width of the smoke trail without changing the main smoke body.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.25F, .max = 2.5F});
    values.m_movementSmokeReform = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:reform", "Changes how long moving smoke takes to condense back into the window after movement stops, in seconds.", 0.48F,
        Config::Values::SFloatValueOptions{.min = 0.15F, .max = 1.5F});
    values.m_movementSmokeSettleSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:settle_speed", "Changes how quickly the smoke body expands and reforms after moving or resizing stops. Higher values reform faster; opening and closing times stay the same.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 2.0F});
    values.m_movementSmokeMass = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:mass", "Changes the moving smoke body's size relative to the window. Smaller values make it contract into a denser mass that expands again when movement stops.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.15F, .max = 1.0F});
    values.m_movementSmokeRoundness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:smoke:roundness", "Changes the shape of the moving smoke body without changing its size. Zero keeps the window's rectangular proportions; higher values make it rounder.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:open:enabled", "Turns the selected window opening effect on or off without affecting movement.", true);
    values.m_openLiquidDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:liquid:duration", "Changes how long the liquid pop-out takes, in milliseconds.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openLiquidStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:liquid:strength", "Changes the size and bending of the liquid pop-out. Zero removes the pop-out.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_openLiquidColor = makeShared<Config::Values::CColorValue>("plugin:hyprimate:window:open:options:liquid:color", "Changes the color of the liquid at the edge. A fully transparent color hides the liquid.", 0xff000000);
    values.m_openDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:liquid:default_animation_edge", "Chooses the preferred opening edge for the first window on a workspace. Later windows use their placement; if the chosen edge cannot be used, another valid edge is used.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:liquid:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_edgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:liquid:edge_bounds", "Chooses whether the liquid uses the screen edges or the edges of the work area, which is the screen minus bars and reserved areas.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:liquid:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_emergeDrag = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:liquid:emerge_drag", "Changes how much the opening liquid pulls the window as it pops out. Zero makes the pop-out rigid.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openElasticity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:liquid:elasticity", "Changes how quickly the liquid window snaps back into shape. Higher values make it recover faster.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openMomentum = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:liquid:momentum", "Changes how much the liquid window keeps moving after movement stops. At zero it settles without overshooting.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:duration", "How long the paper ball takes to unfold into the window, in milliseconds.", 600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openPaperCrumpliness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:crumpliness", "How strongly the window is gathered and creased into a paper ball.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:shading", "How strong the lighting and fold shadows appear on the paper. Zero leaves the folds unlit.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:variation", "How much the position, strength and timing of the crumpling vary between animations. Even at zero, animations differ slightly.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperFoldDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:fold_density", "How closely spaced the paper folds are. Lower values make broad folds; higher values make more closely spaced creases.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperStiffness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:paper_stiffness", "How strongly the paper resists bending and forming creases. If set, this overrides the shared `stiffness` for this animation.", 0.72F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperCrumpleSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:crumple_size", "How large the crumpled paper ball is relative to the window. Higher values make a larger ball.", 0.18F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 0.45F});
    values.m_openPaperCrumpleOrigin = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:paper:crumple_origin", "Where the paper gathers into a ball. `cursor` uses the nearest point on the window to the pointer; `random` chooses a different position.", "center",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "center" || value == "random" || value == "cursor" || value == "left" || value == "right" || value == "top" || value == "bottom") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:paper:crumple_origin must be one of: center, random, cursor, left, right, top, bottom"));
        },});
    values.m_openPaperForceDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:paper:force_direction", "How the paper gathers: `inward` pulls toward the chosen origin, `directional` favors one direction, and `rotational` adds twisting.", "inward",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inward" || value == "directional" || value == "rotational") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:paper:force_direction must be one of: inward, directional, rotational"));
        },});
    values.m_openPaperRotationIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:rotation_intensity", "How much the paper twists as it is crumpled.", 0.22F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperUnfoldTension = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:unfold_tension", "How strongly the folded paper is pulled open as the window appears.", 0.62F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:settling", "How quickly paper motion settles and how much folded layers resist sliding. If set, this overrides the shared `settle_damping` for this animation.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperCreasePersistence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:paper:crease_persistence", "How long creases remain visible as the paper unfolds. Higher values make them flatten more slowly.", 0.62F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openPaperSimulationQuality = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:paper:simulation_quality", "How much detail appears in the paper folds. `adaptive` chooses the detail based on window size and current workload; higher detail can cost more performance.", "adaptive",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "adaptive" || value == "low" || value == "medium" || value == "high") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:paper:simulation_quality must be one of: adaptive, low, medium, high"));
        },});
    values.m_openClothDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:cloth:duration", "Changes how long the gathered curtain takes to spread from its top edge and settle flat, in milliseconds.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openClothDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:cloth:default_animation_edge", "Chooses the opening edge remembered for the first window on a workspace when the closing `side` is `origin`. Later windows use their placement; the cloth itself still opens in place.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:cloth:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_openClothEdgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:cloth:edge_bounds", "Chooses whether the remembered opening edge uses the screen or the work area, which is the screen minus bars and reserved areas.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:cloth:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_openClothFlutter = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:cloth:flutter", "Changes the gusts that ripple the cloth. Zero removes flutter, but gravity still moves the window.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openClothShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:cloth:shading", "Changes the light and shadow on the cloth folds. Zero removes the lighting.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openClothShine = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:cloth:shine", "Changes the highlights on the cloth folds. Zero removes them.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openClothVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:cloth:variation", "Changes how much the cloth motion varies between windows. Zero gives every window the same motion.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:duration", "Changes how long the swarm takes to arrive and form the window, in milliseconds.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openSwarmLoneWindowSides = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:swarm:lone_window_sides", "Chooses the screen sides creatures enter from for the first window on a workspace. Later windows use the side where they appear.", "all",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (detail::parse_lone_window_sides(value)) {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:swarm:lone_window_sides must be a comma-separated list of: top, bottom, left, right, all"));
        },});
    values.m_openBubbleDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:duration", "How long the opening takes, in milliseconds. Small bubbles appear first, then the window bubble grows and settles into the window shape.", 1000.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openBubbleCount = makeShared<Config::Values::CIntValue>("plugin:hyprimate:window:open:options:bubble:count", "The maximum number of small bubbles visible at once while the window opens. As bubbles merge or pop, new ones can appear; zero forms the window bubble without them.", 140,
        Config::Values::SIntValueOptions{.min = 0, .max = 160});
    values.m_openBubbleBirthRate = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:birth_rate", "How quickly small bubbles appear while the window opens. Higher values make the foam busier within the `count` limit.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.25F, .max = 2.0F});
    values.m_openBubbleSizeVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:size_variation", "How much the starting sizes of small bubbles differ. Even at zero, bubbles can grow larger by merging.", 0.75F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openBubbleGrowthVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:growth_variation", "How much small bubbles differ in how quickly they appear and grow. Even at zero, merging and pressure can make their growth speeds differ.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openBubbleInteraction = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:interaction", "How strongly small bubbles push against and stick to each other and the growing window bubble.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.25F, .max = 2.0F});
    values.m_openBubbleDamping = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:damping", "How quickly the small bubbles slow down. Higher values calm the foam sooner; lower values let bubbles keep moving longer.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.5F, .max = 2.0F});
    values.m_openBubbleBuoyancy = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:buoyancy", "How strongly small bubbles drift upward. Zero removes upward drift, but bubbles can still move with the liquid or when they touch.", 1.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 2.0F});
    values.m_openBubbleLinger = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:bubble:linger", "How long small bubbles last before popping. Higher values leave them around the opened window longer, but all pop within the animation duration.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSmokeDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:smoke:duration", "Sets how long smoke takes to gather and form the opening window, in milliseconds.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_openSmokeTurbulence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:smoke:turbulence", "Changes the strength of rolling folds and curling wisps in the smoke.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSmokeDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:smoke:direction", "Chooses where opening smoke comes from: `inside` starts at a random point inside the window, while an edge streams smoke from that screen edge. An edge the window does not face uses liquid's opening-edge choice instead.", "inside",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inside" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:open:options:smoke:direction must be one of: inside, top, bottom, left, right"));
        },});
    values.m_closeEnabled = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:close:enabled", "Turns the selected window closing effect on or off without affecting movement. When off, Hyprland handles closing normally.", true);
    values.m_closeLiquidDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:liquid:duration", "Changes how long the window takes to drain to the screen edge, in milliseconds.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeLiquidStrength = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:liquid:strength", "Changes how much the window bends as it drains away. At zero it closes without the liquid animation.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.5F});
    values.m_closeLiquidColor = makeShared<Config::Values::CColorValue>("plugin:hyprimate:window:close:options:liquid:color", "Changes the color of the liquid at the edge. A fully transparent color hides the liquid.", 0xff000000);
    values.m_closeDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:liquid:default_animation_edge", "Chooses the preferred closing edge for the last window on a workspace when `side` is `auto`. Other windows use their placement; if the chosen edge cannot be used, another valid edge is used.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:liquid:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_closeSide = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:liquid:side", "Chooses where the window drains away: `auto` uses the side where it appeared, `nearest` the nearest valid edge, `origin` the edge it opened from, or a fixed edge. An unusable choice falls back to normal edge selection.", "auto",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "auto" || value == "nearest" || value == "origin" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:liquid:side must be one of: auto, nearest, origin, top, bottom, left, right"));
        },});
    values.m_closeEdgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:liquid:edge_bounds", "Chooses whether the liquid uses the screen edges or the edges of the work area, which is the screen minus bars and reserved areas.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:liquid:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_closeSplash = makeShared<Config::Values::CBoolValue>("plugin:hyprimate:window:close:options:liquid:splash", "Shows a small splash at the edge where the window closes. Turning this off removes the closing liquid.", true);
    values.m_closeElasticity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:liquid:elasticity", "Changes how quickly the liquid window snaps back into shape. Higher values make it recover faster.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeMomentum = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:liquid:momentum", "Changes how quickly the window dives toward the edge as it closes. Higher values make the dive advance faster.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:duration", "How long the window takes to crumple into a paper ball and vanish, in milliseconds.", 500.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closePaperCrumpliness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:crumpliness", "How strongly the window is gathered and creased into a paper ball.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:shading", "How strong the lighting and fold shadows appear on the paper. Zero leaves the folds unlit.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:variation", "How much the position, strength and timing of the crumpling vary between animations. Even at zero, animations differ slightly.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperFoldDensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:fold_density", "How closely spaced the paper folds are. Lower values make broad folds; higher values make more closely spaced creases.", 0.55F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperStiffness = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:paper_stiffness", "How strongly the paper resists bending and forming creases. If set, this overrides the shared `stiffness` for this animation.", 0.72F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperCrumpleSize = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:crumple_size", "How large the crumpled paper ball is relative to the window. Higher values make a larger ball.", 0.18F,
        Config::Values::SFloatValueOptions{.min = 0.1F, .max = 0.45F});
    values.m_closePaperCrumpleOrigin = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:paper:crumple_origin", "Where the paper gathers into a ball. `cursor` uses the nearest point on the window to the pointer; `random` chooses a different position.", "center",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "center" || value == "random" || value == "cursor" || value == "left" || value == "right" || value == "top" || value == "bottom") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:paper:crumple_origin must be one of: center, random, cursor, left, right, top, bottom"));
        },});
    values.m_closePaperForceDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:paper:force_direction", "How the paper gathers: `inward` pulls toward the chosen origin, `directional` favors one direction, and `rotational` adds twisting.", "inward",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inward" || value == "directional" || value == "rotational") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:paper:force_direction must be one of: inward, directional, rotational"));
        },});
    values.m_closePaperRotationIntensity = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:rotation_intensity", "How much the paper twists as it is crumpled.", 0.22F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:paper:settling", "How quickly paper motion settles and how much folded layers resist sliding. If set, this overrides the shared `settle_damping` for this animation.", 0.45F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closePaperSimulationQuality = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:paper:simulation_quality", "How much detail appears in the paper folds. `adaptive` chooses the detail based on window size and current workload; higher detail can cost more performance.", "adaptive",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "adaptive" || value == "low" || value == "medium" || value == "high") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:paper:simulation_quality must be one of: adaptive, low, medium, high"));
        },});
    values.m_closeClothDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:cloth:duration", "Changes how long the curtain's top edge takes to carry it beyond the selected screen edge, in milliseconds.", 900.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeClothDefaultAnimationEdge = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:cloth:default_animation_edge", "Chooses the preferred closing edge for the last window on a workspace when `side` is `auto`. If the chosen edge cannot be used, another valid edge is used.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "bottom" || value == "top" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:cloth:default_animation_edge must be one of: bottom, top, left, right"));
        },});
    values.m_closeClothSide = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:cloth:side", "Chooses where the window leaves: `auto` uses the side where it appeared, `nearest` the nearest valid edge, `origin` the edge it opened from, or a fixed edge. An unusable choice falls back to normal edge selection.", "auto",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "auto" || value == "nearest" || value == "origin" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:cloth:side must be one of: auto, nearest, origin, top, bottom, left, right"));
        },});
    values.m_closeClothEdgeBounds = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:cloth:edge_bounds", "Chooses whether the closing edge is selected from the screen or the work area, which is the screen minus bars and reserved areas. The cloth still travels beyond the screen before disappearing.", "screen",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "screen" || value == "work_area") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:cloth:edge_bounds must be one of: screen, work_area"));
        },});
    values.m_closeClothFlutter = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:cloth:flutter", "Changes the gusts that ripple the cloth. Zero removes flutter, but gravity still moves the window.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeClothShading = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:cloth:shading", "Changes the light and shadow on the cloth folds. Zero removes the lighting.", 0.7F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeClothShine = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:cloth:shine", "Changes the highlights on the cloth folds. Zero removes them.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeClothVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:cloth:variation", "Changes how much the cloth motion varies between windows. Zero gives every window the same motion.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:duration", "Changes how long the swarm takes to break up and leave the window, in milliseconds.", 0.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeSwarmLoneWindowSides = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:swarm:lone_window_sides", "Chooses the screen sides creatures leave through for the last window on a workspace. Other windows use the side where they sit.", "all",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (detail::parse_lone_window_sides(value)) {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:swarm:lone_window_sides must be a comma-separated list of: top, bottom, left, right, all"));
        },});
    values.m_closeBubbleDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:bubble:duration", "How long the bubble takes to thin, tear into strands and droplets, and disappear, in milliseconds.", 420.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeSmokeDuration = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:smoke:duration", "Sets how long the closing window takes to gather into smoke and leave, in milliseconds. Trailing wisps can fade briefly afterward.", 1600.0F,
        Config::Values::SFloatValueOptions{.min = 0.0F});
    values.m_closeSmokeTurbulence = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:smoke:turbulence", "Changes the strength of rolling folds and curling wisps in the smoke.", 0.65F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSmokeDirection = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:smoke:direction", "Chooses where closing smoke goes: `inside` gathers it at a random point in the window; an edge draws it toward that screen edge. An edge the window does not face uses liquid's closing-edge choice instead.", "bottom",
        Config::Values::SStringValueOptions{.validator = [](const Config::STRING& value) -> std::expected<void, std::string> {
            if (value == "inside" || value == "top" || value == "bottom" || value == "left" || value == "right") {
                return {};
            }
            return std::unexpected(std::string("plugin:hyprimate:window:close:options:smoke:direction must be one of: inside, top, bottom, left, right"));
        },});
    values.m_movementSwarmSprite = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:movement:options:swarm:sprite", "Changes the creatures that carry the window. Use a sprite name from the sprites directory, with or without .png, or a PNG path; the image must have four columns and two rows of frames, with transparency shaping each creature.", "spider");
    values.m_movementSwarmCount = makeShared<Config::Values::CIntValue>("plugin:hyprimate:window:movement:options:swarm:count", "Changes how many creatures carry each window. Fewer creatures carry larger pieces.", 250,
        Config::Values::SIntValueOptions{.min = 1, .max = 400});
    values.m_movementSwarmSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:speed", "Changes how fast the creatures travel, in pixels per second.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_movementSwarmStagger = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:stagger", "Spreads the creatures' arrivals or departures over this many seconds in random order. Moving a window releases them over half that time; zero makes them move together.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_movementSwarmCohesion = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:cohesion", "Changes how closely nearby creatures travel together. Zero lets each find its own way.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSwarmSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:separation", "Changes how much creatures avoid and bump into each other. Zero lets them pass through each other.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSwarmAgility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:agility", "Changes how quickly creatures accelerate and turn. Higher values keep them together during faster movement; lower values let them spread out and trail farther behind.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSwarmSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:settling", "Changes how quickly creatures regroup and merge back into the window. Lower values make them mill about longer.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSwarmWander = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:wander", "Changes how much creatures wander and hesitate on their way. Zero makes them follow their routes steadily.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_movementSwarmVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:movement:options:swarm:variation", "Changes how much creatures differ in speed, grip and curved paths. Zero makes them travel straight and alike.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmSprite = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:open:options:swarm:sprite", "Changes the creatures that carry the window. Use a sprite name from the sprites directory, with or without .png, or a PNG path; the image must have four columns and two rows of frames, with transparency shaping each creature.", "spider");
    values.m_openSwarmCount = makeShared<Config::Values::CIntValue>("plugin:hyprimate:window:open:options:swarm:count", "Changes how many creatures carry each window. Fewer creatures carry larger pieces.", 250,
        Config::Values::SIntValueOptions{.min = 1, .max = 400});
    values.m_openSwarmSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:speed", "Changes how fast the creatures travel, in pixels per second.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_openSwarmStagger = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:stagger", "Spreads the creatures' arrivals or departures over this many seconds in random order. Moving a window releases them over half that time; zero makes them move together.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_openSwarmCohesion = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:cohesion", "Changes how closely nearby creatures travel together. Zero lets each find its own way.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:separation", "Changes how much creatures avoid and bump into each other. Zero lets them pass through each other.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmAgility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:agility", "Changes how quickly creatures accelerate and turn. Higher values keep them together during faster movement; lower values let them spread out and trail farther behind.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:settling", "Changes how quickly creatures regroup and merge back into the window. Lower values make them mill about longer.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmWander = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:wander", "Changes how much creatures wander and hesitate on their way. Zero makes them follow their routes steadily.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_openSwarmVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:open:options:swarm:variation", "Changes how much creatures differ in speed, grip and curved paths. Zero makes them travel straight and alike.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmSprite = makeShared<Config::Values::CStringValue>("plugin:hyprimate:window:close:options:swarm:sprite", "Changes the creatures that carry the window. Use a sprite name from the sprites directory, with or without .png, or a PNG path; the image must have four columns and two rows of frames, with transparency shaping each creature.", "spider");
    values.m_closeSwarmCount = makeShared<Config::Values::CIntValue>("plugin:hyprimate:window:close:options:swarm:count", "Changes how many creatures carry each window. Fewer creatures carry larger pieces.", 250,
        Config::Values::SIntValueOptions{.min = 1, .max = 400});
    values.m_closeSwarmSpeed = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:speed", "Changes how fast the creatures travel, in pixels per second.", 1400.0F,
        Config::Values::SFloatValueOptions{.min = 100.0F, .max = 6000.0F});
    values.m_closeSwarmStagger = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:stagger", "Spreads the creatures' arrivals or departures over this many seconds in random order. Moving a window releases them over half that time; zero makes them move together.", 0.6F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 3.0F});
    values.m_closeSwarmCohesion = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:cohesion", "Changes how closely nearby creatures travel together. Zero lets each find its own way.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmSeparation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:separation", "Changes how much creatures avoid and bump into each other. Zero lets them pass through each other.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmAgility = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:agility", "Changes how quickly creatures accelerate and turn. Higher values keep them together during faster movement; lower values let them spread out and trail farther behind.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmSettling = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:settling", "Changes how quickly creatures regroup and merge back into the window. Lower values make them mill about longer.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmWander = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:wander", "Changes how much creatures wander and hesitate on their way. Zero makes them follow their routes steadily.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    values.m_closeSwarmVariation = makeShared<Config::Values::CFloatValue>("plugin:hyprimate:window:close:options:swarm:variation", "Changes how much creatures differ in speed, grip and curved paths. Zero makes them travel straight and alike.", 0.5F,
        Config::Values::SFloatValueOptions{.min = 0.0F, .max = 1.0F});
    if (!HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBurnBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalConstructionDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBurnDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidViscosity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidElasticity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidMomentum)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothSpringiness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothGravity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothFlutter)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothShine)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleMicrobubbles)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleTrail)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleShape)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleRoundness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleShapeSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleTransparency)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeTurbulence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeTrail)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidColor)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidEdgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidEmergeDrag)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperCrumpliness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperFoldDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperPaperStiffness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperCrumpleSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperCrumpleOrigin)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperForceDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperRotationIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalPaperSimulationQuality)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothEdgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSwarmDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSwarmLoneWindowSides)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalBubbleDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalSmokeDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidSide)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalLiquidSplash)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_globalClothSide)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceStyle)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationCurve)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationGapFillStyle)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationGapFillColor)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationGapFillBlur)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceRotationKeepOverlaysStatic)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopWindowMode)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopOverlayMode)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopPlanetLayout)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopCurve)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopLiveBoundary)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopSamplingQuality)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopPlanetSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopPlanetSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopSolarVerticalSpread)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopSolarBackgroundScale)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopPlanetCoverage)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopIndirectBrightness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopElevation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopFade)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopRotationEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopRotationLimit)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopStarsEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopStarDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopStarParallax)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopAtmosphereEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopAtmosphereIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopAtmosphereThickness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopLightingEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopLightDirectionX)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopLightDirectionY)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopLightDirectionZ)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopNightBrightness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopCloudsEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopCloudCoverage)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopCloudOpacity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopCloudSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopDepthEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopDepthStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspacePlanetHopDepthSource)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeVariant)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeCurve)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeSolidCubeTilt)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeSolidZoom)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeInsideOutCubeTilt)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceCubeInsideOutZoom)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaVariant)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaWindowBehavior)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaViscosity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCoolingRate)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustAmount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaGlowIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaDetailPreservation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaTrailSmear)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaEdgeDrip)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaAshAmount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCoolingFlowLeadingBulge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCoolingFlowTrailingStretch)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCoolingFlowMoltenTurbulence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaBasaltFlowCrustThickness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaBasaltFlowFissureWidth)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaBasaltFlowEmberVisibility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaBasaltFlowMassDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaPahoehoeRopeStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaPahoehoeFoldScale)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaPahoehoeRippleSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaPahoehoeSurfaceRoll)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesPlateSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesPlateRigidity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesSeamGlow)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesPlateDrift)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesPlateCompression)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceLavaCrustPlatesSubmeltVisibility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_wallpaperEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_wallpaperEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_wallpaperEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_wallpaperSourceNamespace)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_enabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_duringWorkspaceSwitch)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_style)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_moveEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_moveEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_moveEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_resizeEffect)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_resizeEffectParameters)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_resizeEffectDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_liquidOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_liquidCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_liquidMovementBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_clothOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_clothCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_clothMovementBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_bubbleOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_bubbleCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_bubbleMovementBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeMovementBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnOpenBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnCloseBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnMovementBackend)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openConstructionDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeConstructionDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_constructionWorkerSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnFragmentDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnEmberDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnWindDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnWindStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnGravityStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnScorchLifetime)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnHealingDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnMovementSmokeDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBurnDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeBurnDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnClosingStyle)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnDebrisDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_burnCurlIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperStiffness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperInertia)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperSettleDamping)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperMoveStyle)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperFlutterAirResistance)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperFlutterIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperFlutterFrequency)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperFlutterLift)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperFlutterTorsion)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperGlideFriction)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperGlideCornerLift)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperGlideEdgeCurl)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperGlideShadowSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperResizeFoldIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperResizeCurlIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_paperResizeCreaseDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmSprite)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmCount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmStagger)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmCohesion)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmAgility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmWander)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_swarmVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeColor)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_smokeVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_workspaceMovement)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementConstructionVariant)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementLiquidStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_viscosity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_elasticity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_momentum)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_variation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothSpringiness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothGravity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothFlutter)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothShine)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementClothVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleMicrobubbles)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleTrail)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleShape)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleRoundness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleShapeSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementBubbleTransparency)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeTurbulence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeTrail)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeDragFollow)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeTrailLength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeTrailLifetime)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeTrailThickness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeReform)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeSettleSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeMass)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSmokeRoundness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openLiquidDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openLiquidStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openLiquidColor)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_edgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_emergeDrag)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openElasticity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openMomentum)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperCrumpliness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperFoldDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperStiffness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperCrumpleSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperCrumpleOrigin)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperForceDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperRotationIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperUnfoldTension)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperCreasePersistence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openPaperSimulationQuality)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothEdgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothFlutter)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothShine)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openClothVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmLoneWindowSides)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleCount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleBirthRate)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleSizeVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleGrowthVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleInteraction)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleDamping)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleBuoyancy)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openBubbleLinger)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSmokeDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSmokeTurbulence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSmokeDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeEnabled)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeLiquidDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeLiquidStrength)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeLiquidColor)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSide)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeEdgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSplash)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeElasticity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeMomentum)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperCrumpliness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperFoldDensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperStiffness)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperCrumpleSize)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperCrumpleOrigin)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperForceDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperRotationIntensity)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closePaperSimulationQuality)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothDefaultAnimationEdge)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothSide)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothEdgeBounds)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothFlutter)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothShading)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothShine)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeClothVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmLoneWindowSides)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeBubbleDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSmokeDuration)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSmokeTurbulence)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSmokeDirection)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmSprite)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmCount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmStagger)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmCohesion)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmAgility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmWander)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_movementSwarmVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmSprite)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmCount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmStagger)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmCohesion)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmAgility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmWander)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_openSwarmVariation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmSprite)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmCount)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmSpeed)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmStagger)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmCohesion)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmSeparation)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmAgility)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmSettling)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmWander)
     || !HyprlandAPI::addConfigValueV2(handle, values.m_closeSwarmVariation)) {
        throw std::runtime_error("[hyprimate] failed to register configuration values");
    }
    values.m_globalLiquidBackendSet.bind("plugin:hyprimate:window:options:liquid:backend");
    values.m_globalPaperBackendSet.bind("plugin:hyprimate:window:options:paper:backend");
    values.m_globalClothBackendSet.bind("plugin:hyprimate:window:options:cloth:backend");
    values.m_globalBubbleBackendSet.bind("plugin:hyprimate:window:options:bubble:backend");
    values.m_globalSmokeBackendSet.bind("plugin:hyprimate:window:options:smoke:backend");
    values.m_globalBurnBackendSet.bind("plugin:hyprimate:window:options:burn:backend");
    values.m_globalConstructionDurationSet.bind("plugin:hyprimate:window:options:construction:duration");
    values.m_globalBurnDurationSet.bind("plugin:hyprimate:window:options:burn:duration");
    values.m_globalLiquidStrengthSet.bind("plugin:hyprimate:window:options:liquid:strength");
    values.m_globalLiquidViscositySet.bind("plugin:hyprimate:window:options:liquid:viscosity");
    values.m_globalLiquidElasticitySet.bind("plugin:hyprimate:window:options:liquid:elasticity");
    values.m_globalLiquidMomentumSet.bind("plugin:hyprimate:window:options:liquid:momentum");
    values.m_globalLiquidVariationSet.bind("plugin:hyprimate:window:options:liquid:variation");
    values.m_globalClothStrengthSet.bind("plugin:hyprimate:window:options:cloth:strength");
    values.m_globalClothSpringinessSet.bind("plugin:hyprimate:window:options:cloth:springiness");
    values.m_globalClothGravitySet.bind("plugin:hyprimate:window:options:cloth:gravity");
    values.m_globalClothFlutterSet.bind("plugin:hyprimate:window:options:cloth:flutter");
    values.m_globalClothShadingSet.bind("plugin:hyprimate:window:options:cloth:shading");
    values.m_globalClothShineSet.bind("plugin:hyprimate:window:options:cloth:shine");
    values.m_globalClothVariationSet.bind("plugin:hyprimate:window:options:cloth:variation");
    values.m_globalBubbleStrengthSet.bind("plugin:hyprimate:window:options:bubble:strength");
    values.m_globalBubbleMicrobubblesSet.bind("plugin:hyprimate:window:options:bubble:microbubbles");
    values.m_globalBubbleTrailSet.bind("plugin:hyprimate:window:options:bubble:trail");
    values.m_globalBubbleShapeSet.bind("plugin:hyprimate:window:options:bubble:shape");
    values.m_globalBubbleRoundnessSet.bind("plugin:hyprimate:window:options:bubble:roundness");
    values.m_globalBubbleShapeSpeedSet.bind("plugin:hyprimate:window:options:bubble:shape_speed");
    values.m_globalBubbleTransparencySet.bind("plugin:hyprimate:window:options:bubble:transparency");
    values.m_globalSmokeStrengthSet.bind("plugin:hyprimate:window:options:smoke:strength");
    values.m_globalSmokeTurbulenceSet.bind("plugin:hyprimate:window:options:smoke:turbulence");
    values.m_globalSmokeTrailSet.bind("plugin:hyprimate:window:options:smoke:trail");
    values.m_globalLiquidDurationSet.bind("plugin:hyprimate:window:options:liquid:duration");
    values.m_globalLiquidColorSet.bind("plugin:hyprimate:window:options:liquid:color");
    values.m_globalLiquidDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:options:liquid:default_animation_edge");
    values.m_globalLiquidEdgeBoundsSet.bind("plugin:hyprimate:window:options:liquid:edge_bounds");
    values.m_globalLiquidEmergeDragSet.bind("plugin:hyprimate:window:options:liquid:emerge_drag");
    values.m_globalPaperDurationSet.bind("plugin:hyprimate:window:options:paper:duration");
    values.m_globalPaperCrumplinessSet.bind("plugin:hyprimate:window:options:paper:crumpliness");
    values.m_globalPaperShadingSet.bind("plugin:hyprimate:window:options:paper:shading");
    values.m_globalPaperVariationSet.bind("plugin:hyprimate:window:options:paper:variation");
    values.m_globalPaperFoldDensitySet.bind("plugin:hyprimate:window:options:paper:fold_density");
    values.m_globalPaperPaperStiffnessSet.bind("plugin:hyprimate:window:options:paper:paper_stiffness");
    values.m_globalPaperCrumpleSizeSet.bind("plugin:hyprimate:window:options:paper:crumple_size");
    values.m_globalPaperCrumpleOriginSet.bind("plugin:hyprimate:window:options:paper:crumple_origin");
    values.m_globalPaperForceDirectionSet.bind("plugin:hyprimate:window:options:paper:force_direction");
    values.m_globalPaperRotationIntensitySet.bind("plugin:hyprimate:window:options:paper:rotation_intensity");
    values.m_globalPaperSettlingSet.bind("plugin:hyprimate:window:options:paper:settling");
    values.m_globalPaperSimulationQualitySet.bind("plugin:hyprimate:window:options:paper:simulation_quality");
    values.m_globalClothDurationSet.bind("plugin:hyprimate:window:options:cloth:duration");
    values.m_globalClothDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:options:cloth:default_animation_edge");
    values.m_globalClothEdgeBoundsSet.bind("plugin:hyprimate:window:options:cloth:edge_bounds");
    values.m_globalSwarmDurationSet.bind("plugin:hyprimate:window:options:swarm:duration");
    values.m_globalSwarmLoneWindowSidesSet.bind("plugin:hyprimate:window:options:swarm:lone_window_sides");
    values.m_globalBubbleDurationSet.bind("plugin:hyprimate:window:options:bubble:duration");
    values.m_globalSmokeDurationSet.bind("plugin:hyprimate:window:options:smoke:duration");
    values.m_globalSmokeDirectionSet.bind("plugin:hyprimate:window:options:smoke:direction");
    values.m_globalLiquidSideSet.bind("plugin:hyprimate:window:options:liquid:side");
    values.m_globalLiquidSplashSet.bind("plugin:hyprimate:window:options:liquid:splash");
    values.m_globalClothSideSet.bind("plugin:hyprimate:window:options:cloth:side");
    values.m_liquidOpenBackendSet.bind("plugin:hyprimate:window:open:options:liquid:backend");
    values.m_liquidCloseBackendSet.bind("plugin:hyprimate:window:close:options:liquid:backend");
    values.m_liquidMovementBackendSet.bind("plugin:hyprimate:window:movement:options:liquid:backend");
    values.m_paperOpenBackendSet.bind("plugin:hyprimate:window:open:options:paper:backend");
    values.m_paperCloseBackendSet.bind("plugin:hyprimate:window:close:options:paper:backend");
    values.m_clothOpenBackendSet.bind("plugin:hyprimate:window:open:options:cloth:backend");
    values.m_clothCloseBackendSet.bind("plugin:hyprimate:window:close:options:cloth:backend");
    values.m_clothMovementBackendSet.bind("plugin:hyprimate:window:movement:options:cloth:backend");
    values.m_bubbleOpenBackendSet.bind("plugin:hyprimate:window:open:options:bubble:backend");
    values.m_bubbleCloseBackendSet.bind("plugin:hyprimate:window:close:options:bubble:backend");
    values.m_bubbleMovementBackendSet.bind("plugin:hyprimate:window:movement:options:bubble:backend");
    values.m_smokeOpenBackendSet.bind("plugin:hyprimate:window:open:options:smoke:backend");
    values.m_smokeCloseBackendSet.bind("plugin:hyprimate:window:close:options:smoke:backend");
    values.m_smokeMovementBackendSet.bind("plugin:hyprimate:window:movement:options:smoke:backend");
    values.m_burnOpenBackendSet.bind("plugin:hyprimate:window:open:options:burn:backend");
    values.m_burnCloseBackendSet.bind("plugin:hyprimate:window:close:options:burn:backend");
    values.m_burnMovementBackendSet.bind("plugin:hyprimate:window:movement:options:burn:backend");
    values.m_openConstructionDurationSet.bind("plugin:hyprimate:window:open:options:construction:duration");
    values.m_closeConstructionDurationSet.bind("plugin:hyprimate:window:close:options:construction:duration");
    values.m_openBurnDurationSet.bind("plugin:hyprimate:window:open:options:burn:duration");
    values.m_closeBurnDurationSet.bind("plugin:hyprimate:window:close:options:burn:duration");
    values.m_paperStiffnessSet.bind("plugin:hyprimate:window:options:paper:stiffness");
    values.m_paperSettleDampingSet.bind("plugin:hyprimate:window:options:paper:settle_damping");
    values.m_movementLiquidStrengthSet.bind("plugin:hyprimate:window:movement:options:liquid:strength");
    values.m_viscositySet.bind("plugin:hyprimate:window:movement:options:liquid:viscosity");
    values.m_elasticitySet.bind("plugin:hyprimate:window:movement:options:liquid:elasticity");
    values.m_momentumSet.bind("plugin:hyprimate:window:movement:options:liquid:momentum");
    values.m_variationSet.bind("plugin:hyprimate:window:movement:options:liquid:variation");
    values.m_movementClothStrengthSet.bind("plugin:hyprimate:window:movement:options:cloth:strength");
    values.m_movementClothSpringinessSet.bind("plugin:hyprimate:window:movement:options:cloth:springiness");
    values.m_movementClothGravitySet.bind("plugin:hyprimate:window:movement:options:cloth:gravity");
    values.m_movementClothFlutterSet.bind("plugin:hyprimate:window:movement:options:cloth:flutter");
    values.m_movementClothShadingSet.bind("plugin:hyprimate:window:movement:options:cloth:shading");
    values.m_movementClothShineSet.bind("plugin:hyprimate:window:movement:options:cloth:shine");
    values.m_movementClothVariationSet.bind("plugin:hyprimate:window:movement:options:cloth:variation");
    values.m_movementBubbleStrengthSet.bind("plugin:hyprimate:window:movement:options:bubble:strength");
    values.m_movementBubbleMicrobubblesSet.bind("plugin:hyprimate:window:movement:options:bubble:microbubbles");
    values.m_movementBubbleTrailSet.bind("plugin:hyprimate:window:movement:options:bubble:trail");
    values.m_movementBubbleShapeSet.bind("plugin:hyprimate:window:movement:options:bubble:shape");
    values.m_movementBubbleRoundnessSet.bind("plugin:hyprimate:window:movement:options:bubble:roundness");
    values.m_movementBubbleShapeSpeedSet.bind("plugin:hyprimate:window:movement:options:bubble:shape_speed");
    values.m_movementBubbleTransparencySet.bind("plugin:hyprimate:window:movement:options:bubble:transparency");
    values.m_movementSmokeStrengthSet.bind("plugin:hyprimate:window:movement:options:smoke:strength");
    values.m_movementSmokeTurbulenceSet.bind("plugin:hyprimate:window:movement:options:smoke:turbulence");
    values.m_movementSmokeTrailSet.bind("plugin:hyprimate:window:movement:options:smoke:trail");
    values.m_openLiquidDurationSet.bind("plugin:hyprimate:window:open:options:liquid:duration");
    values.m_openLiquidStrengthSet.bind("plugin:hyprimate:window:open:options:liquid:strength");
    values.m_openLiquidColorSet.bind("plugin:hyprimate:window:open:options:liquid:color");
    values.m_openDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:open:options:liquid:default_animation_edge");
    values.m_edgeBoundsSet.bind("plugin:hyprimate:window:open:options:liquid:edge_bounds");
    values.m_emergeDragSet.bind("plugin:hyprimate:window:open:options:liquid:emerge_drag");
    values.m_openElasticitySet.bind("plugin:hyprimate:window:open:options:liquid:elasticity");
    values.m_openMomentumSet.bind("plugin:hyprimate:window:open:options:liquid:momentum");
    values.m_openPaperDurationSet.bind("plugin:hyprimate:window:open:options:paper:duration");
    values.m_openPaperCrumplinessSet.bind("plugin:hyprimate:window:open:options:paper:crumpliness");
    values.m_openPaperShadingSet.bind("plugin:hyprimate:window:open:options:paper:shading");
    values.m_openPaperVariationSet.bind("plugin:hyprimate:window:open:options:paper:variation");
    values.m_openPaperFoldDensitySet.bind("plugin:hyprimate:window:open:options:paper:fold_density");
    values.m_openPaperStiffnessSet.bind("plugin:hyprimate:window:open:options:paper:paper_stiffness");
    values.m_openPaperCrumpleSizeSet.bind("plugin:hyprimate:window:open:options:paper:crumple_size");
    values.m_openPaperCrumpleOriginSet.bind("plugin:hyprimate:window:open:options:paper:crumple_origin");
    values.m_openPaperForceDirectionSet.bind("plugin:hyprimate:window:open:options:paper:force_direction");
    values.m_openPaperRotationIntensitySet.bind("plugin:hyprimate:window:open:options:paper:rotation_intensity");
    values.m_openPaperSettlingSet.bind("plugin:hyprimate:window:open:options:paper:settling");
    values.m_openPaperSimulationQualitySet.bind("plugin:hyprimate:window:open:options:paper:simulation_quality");
    values.m_openClothDurationSet.bind("plugin:hyprimate:window:open:options:cloth:duration");
    values.m_openClothDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:open:options:cloth:default_animation_edge");
    values.m_openClothEdgeBoundsSet.bind("plugin:hyprimate:window:open:options:cloth:edge_bounds");
    values.m_openClothFlutterSet.bind("plugin:hyprimate:window:open:options:cloth:flutter");
    values.m_openClothShadingSet.bind("plugin:hyprimate:window:open:options:cloth:shading");
    values.m_openClothShineSet.bind("plugin:hyprimate:window:open:options:cloth:shine");
    values.m_openClothVariationSet.bind("plugin:hyprimate:window:open:options:cloth:variation");
    values.m_openSwarmDurationSet.bind("plugin:hyprimate:window:open:options:swarm:duration");
    values.m_openSwarmLoneWindowSidesSet.bind("plugin:hyprimate:window:open:options:swarm:lone_window_sides");
    values.m_openBubbleDurationSet.bind("plugin:hyprimate:window:open:options:bubble:duration");
    values.m_openSmokeDurationSet.bind("plugin:hyprimate:window:open:options:smoke:duration");
    values.m_openSmokeTurbulenceSet.bind("plugin:hyprimate:window:open:options:smoke:turbulence");
    values.m_openSmokeDirectionSet.bind("plugin:hyprimate:window:open:options:smoke:direction");
    values.m_closeLiquidDurationSet.bind("plugin:hyprimate:window:close:options:liquid:duration");
    values.m_closeLiquidStrengthSet.bind("plugin:hyprimate:window:close:options:liquid:strength");
    values.m_closeLiquidColorSet.bind("plugin:hyprimate:window:close:options:liquid:color");
    values.m_closeDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:close:options:liquid:default_animation_edge");
    values.m_closeSideSet.bind("plugin:hyprimate:window:close:options:liquid:side");
    values.m_closeEdgeBoundsSet.bind("plugin:hyprimate:window:close:options:liquid:edge_bounds");
    values.m_closeSplashSet.bind("plugin:hyprimate:window:close:options:liquid:splash");
    values.m_closeElasticitySet.bind("plugin:hyprimate:window:close:options:liquid:elasticity");
    values.m_closeMomentumSet.bind("plugin:hyprimate:window:close:options:liquid:momentum");
    values.m_closePaperDurationSet.bind("plugin:hyprimate:window:close:options:paper:duration");
    values.m_closePaperCrumplinessSet.bind("plugin:hyprimate:window:close:options:paper:crumpliness");
    values.m_closePaperShadingSet.bind("plugin:hyprimate:window:close:options:paper:shading");
    values.m_closePaperVariationSet.bind("plugin:hyprimate:window:close:options:paper:variation");
    values.m_closePaperFoldDensitySet.bind("plugin:hyprimate:window:close:options:paper:fold_density");
    values.m_closePaperStiffnessSet.bind("plugin:hyprimate:window:close:options:paper:paper_stiffness");
    values.m_closePaperCrumpleSizeSet.bind("plugin:hyprimate:window:close:options:paper:crumple_size");
    values.m_closePaperCrumpleOriginSet.bind("plugin:hyprimate:window:close:options:paper:crumple_origin");
    values.m_closePaperForceDirectionSet.bind("plugin:hyprimate:window:close:options:paper:force_direction");
    values.m_closePaperRotationIntensitySet.bind("plugin:hyprimate:window:close:options:paper:rotation_intensity");
    values.m_closePaperSettlingSet.bind("plugin:hyprimate:window:close:options:paper:settling");
    values.m_closePaperSimulationQualitySet.bind("plugin:hyprimate:window:close:options:paper:simulation_quality");
    values.m_closeClothDurationSet.bind("plugin:hyprimate:window:close:options:cloth:duration");
    values.m_closeClothDefaultAnimationEdgeSet.bind("plugin:hyprimate:window:close:options:cloth:default_animation_edge");
    values.m_closeClothSideSet.bind("plugin:hyprimate:window:close:options:cloth:side");
    values.m_closeClothEdgeBoundsSet.bind("plugin:hyprimate:window:close:options:cloth:edge_bounds");
    values.m_closeClothFlutterSet.bind("plugin:hyprimate:window:close:options:cloth:flutter");
    values.m_closeClothShadingSet.bind("plugin:hyprimate:window:close:options:cloth:shading");
    values.m_closeClothShineSet.bind("plugin:hyprimate:window:close:options:cloth:shine");
    values.m_closeClothVariationSet.bind("plugin:hyprimate:window:close:options:cloth:variation");
    values.m_closeSwarmDurationSet.bind("plugin:hyprimate:window:close:options:swarm:duration");
    values.m_closeSwarmLoneWindowSidesSet.bind("plugin:hyprimate:window:close:options:swarm:lone_window_sides");
    values.m_closeBubbleDurationSet.bind("plugin:hyprimate:window:close:options:bubble:duration");
    values.m_closeSmokeDurationSet.bind("plugin:hyprimate:window:close:options:smoke:duration");
    values.m_closeSmokeTurbulenceSet.bind("plugin:hyprimate:window:close:options:smoke:turbulence");
    values.m_closeSmokeDirectionSet.bind("plugin:hyprimate:window:close:options:smoke:direction");
    values.m_movementSwarmSpriteSet.bind("plugin:hyprimate:window:movement:options:swarm:sprite");
    values.m_movementSwarmCountSet.bind("plugin:hyprimate:window:movement:options:swarm:count");
    values.m_movementSwarmSpeedSet.bind("plugin:hyprimate:window:movement:options:swarm:speed");
    values.m_movementSwarmStaggerSet.bind("plugin:hyprimate:window:movement:options:swarm:stagger");
    values.m_movementSwarmCohesionSet.bind("plugin:hyprimate:window:movement:options:swarm:cohesion");
    values.m_movementSwarmSeparationSet.bind("plugin:hyprimate:window:movement:options:swarm:separation");
    values.m_movementSwarmAgilitySet.bind("plugin:hyprimate:window:movement:options:swarm:agility");
    values.m_movementSwarmSettlingSet.bind("plugin:hyprimate:window:movement:options:swarm:settling");
    values.m_movementSwarmWanderSet.bind("plugin:hyprimate:window:movement:options:swarm:wander");
    values.m_movementSwarmVariationSet.bind("plugin:hyprimate:window:movement:options:swarm:variation");
    values.m_openSwarmSpriteSet.bind("plugin:hyprimate:window:open:options:swarm:sprite");
    values.m_openSwarmCountSet.bind("plugin:hyprimate:window:open:options:swarm:count");
    values.m_openSwarmSpeedSet.bind("plugin:hyprimate:window:open:options:swarm:speed");
    values.m_openSwarmStaggerSet.bind("plugin:hyprimate:window:open:options:swarm:stagger");
    values.m_openSwarmCohesionSet.bind("plugin:hyprimate:window:open:options:swarm:cohesion");
    values.m_openSwarmSeparationSet.bind("plugin:hyprimate:window:open:options:swarm:separation");
    values.m_openSwarmAgilitySet.bind("plugin:hyprimate:window:open:options:swarm:agility");
    values.m_openSwarmSettlingSet.bind("plugin:hyprimate:window:open:options:swarm:settling");
    values.m_openSwarmWanderSet.bind("plugin:hyprimate:window:open:options:swarm:wander");
    values.m_openSwarmVariationSet.bind("plugin:hyprimate:window:open:options:swarm:variation");
    values.m_closeSwarmSpriteSet.bind("plugin:hyprimate:window:close:options:swarm:sprite");
    values.m_closeSwarmCountSet.bind("plugin:hyprimate:window:close:options:swarm:count");
    values.m_closeSwarmSpeedSet.bind("plugin:hyprimate:window:close:options:swarm:speed");
    values.m_closeSwarmStaggerSet.bind("plugin:hyprimate:window:close:options:swarm:stagger");
    values.m_closeSwarmCohesionSet.bind("plugin:hyprimate:window:close:options:swarm:cohesion");
    values.m_closeSwarmSeparationSet.bind("plugin:hyprimate:window:close:options:swarm:separation");
    values.m_closeSwarmAgilitySet.bind("plugin:hyprimate:window:close:options:swarm:agility");
    values.m_closeSwarmSettlingSet.bind("plugin:hyprimate:window:close:options:swarm:settling");
    values.m_closeSwarmWanderSet.bind("plugin:hyprimate:window:close:options:swarm:wander");
    values.m_closeSwarmVariationSet.bind("plugin:hyprimate:window:close:options:swarm:variation");
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): Schema-generated reads include per-setting inheritance decisions.
inline SConfig readConfig(const SConfigValues& values) {
    SConfig config;
    config.liquid.shared.backend = detail::parse_backend(values.m_globalLiquidBackend->value());
    config.paper.shared.backend = detail::parse_backend(values.m_globalPaperBackend->value());
    config.cloth.shared.backend = detail::parse_backend(values.m_globalClothBackend->value());
    config.bubble.shared.backend = detail::parse_backend(values.m_globalBubbleBackend->value());
    config.smoke.shared.backend = detail::parse_backend(values.m_globalSmokeBackend->value());
    config.burn.shared.backend = detail::parse_backend(values.m_globalBurnBackend->value());
    config.construction.shared.duration = detail::clamp_float(values.m_globalConstructionDuration->value(), 0.0F);
    config.burn.shared.duration = detail::clamp_float(values.m_globalBurnDuration->value(), 0.0F);
    config.liquid.shared.strength = detail::clamp_float(values.m_globalLiquidStrength->value(), 0.0F, 1.5F);
    config.liquid.shared.viscosity = detail::clamp_float(values.m_globalLiquidViscosity->value(), 0.0F, 1.0F);
    config.liquid.shared.elasticity = detail::clamp_float(values.m_globalLiquidElasticity->value(), 0.0F, 1.0F);
    config.liquid.shared.momentum = detail::clamp_float(values.m_globalLiquidMomentum->value(), 0.0F, 1.0F);
    config.liquid.shared.variation = detail::clamp_float(values.m_globalLiquidVariation->value(), 0.0F, 1.0F);
    config.cloth.shared.strength = detail::clamp_float(values.m_globalClothStrength->value(), 0.0F, 1.5F);
    config.cloth.shared.springiness = detail::clamp_float(values.m_globalClothSpringiness->value(), 0.0F, 1.0F);
    config.cloth.shared.gravity = detail::clamp_float(values.m_globalClothGravity->value(), 0.0F, 3.0F);
    config.cloth.shared.flutter = detail::clamp_float(values.m_globalClothFlutter->value(), 0.0F, 1.0F);
    config.cloth.shared.shading = detail::clamp_float(values.m_globalClothShading->value(), 0.0F, 1.0F);
    config.cloth.shared.shine = detail::clamp_float(values.m_globalClothShine->value(), 0.0F, 1.0F);
    config.cloth.shared.variation = detail::clamp_float(values.m_globalClothVariation->value(), 0.0F, 1.0F);
    config.bubble.shared.strength = detail::clamp_float(values.m_globalBubbleStrength->value(), 0.0F, 1.5F);
    config.bubble.shared.microbubbles = detail::clamp_float(values.m_globalBubbleMicrobubbles->value(), 0.0F, 1.0F);
    config.bubble.shared.trail = detail::clamp_float(values.m_globalBubbleTrail->value(), 0.0F, 1.0F);
    config.bubble.shared.shape = detail::parse_shape(values.m_globalBubbleShape->value());
    config.bubble.shared.roundness = detail::clamp_float(values.m_globalBubbleRoundness->value(), 0.0F, 1.0F);
    config.bubble.shared.shapeSpeed = detail::clamp_float(values.m_globalBubbleShapeSpeed->value(), 100.0F, 6000.0F);
    config.bubble.shared.transparency = detail::clamp_float(values.m_globalBubbleTransparency->value(), 0.0F, 1.0F);
    config.smoke.shared.strength = detail::clamp_float(values.m_globalSmokeStrength->value(), 0.0F, 1.5F);
    config.smoke.shared.turbulence = detail::clamp_float(values.m_globalSmokeTurbulence->value(), 0.0F, 1.0F);
    config.smoke.shared.trail = detail::clamp_float(values.m_globalSmokeTrail->value(), 0.0F, 1.0F);
    config.liquid.shared.duration = detail::clamp_float(values.m_globalLiquidDuration->value(), 0.0F);
    config.liquid.shared.color = static_cast<std::uint32_t>(values.m_globalLiquidColor->value());
    config.liquid.shared.defaultAnimationEdge = detail::parse_default_animation_edge(values.m_globalLiquidDefaultAnimationEdge->value());
    config.liquid.shared.edgeBounds = detail::parse_edge_bounds(values.m_globalLiquidEdgeBounds->value());
    config.liquid.shared.emergeDrag = detail::clamp_float(values.m_globalLiquidEmergeDrag->value(), 0.0F, 1.0F);
    config.paper.shared.duration = detail::clamp_float(values.m_globalPaperDuration->value(), 0.0F);
    config.paper.shared.crumpliness = detail::clamp_float(values.m_globalPaperCrumpliness->value(), 0.0F, 1.0F);
    config.paper.shared.shading = detail::clamp_float(values.m_globalPaperShading->value(), 0.0F, 1.0F);
    config.paper.shared.variation = detail::clamp_float(values.m_globalPaperVariation->value(), 0.0F, 1.0F);
    config.paper.shared.foldDensity = detail::clamp_float(values.m_globalPaperFoldDensity->value(), 0.0F, 1.0F);
    config.paper.shared.paperStiffness = detail::clamp_float(values.m_globalPaperPaperStiffness->value(), 0.0F, 1.0F);
    config.paper.shared.crumpleSize = detail::clamp_float(values.m_globalPaperCrumpleSize->value(), 0.1F, 0.45F);
    config.paper.shared.crumpleOrigin = detail::parse_crumple_origin(values.m_globalPaperCrumpleOrigin->value());
    config.paper.shared.forceDirection = detail::parse_force_direction(values.m_globalPaperForceDirection->value());
    config.paper.shared.rotationIntensity = detail::clamp_float(values.m_globalPaperRotationIntensity->value(), 0.0F, 1.0F);
    config.paper.shared.settling = detail::clamp_float(values.m_globalPaperSettling->value(), 0.0F, 1.0F);
    config.paper.shared.simulationQuality = detail::parse_simulation_quality(values.m_globalPaperSimulationQuality->value());
    config.cloth.shared.duration = detail::clamp_float(values.m_globalClothDuration->value(), 0.0F);
    config.cloth.shared.defaultAnimationEdge = detail::parse_default_animation_edge(values.m_globalClothDefaultAnimationEdge->value());
    config.cloth.shared.edgeBounds = detail::parse_edge_bounds(values.m_globalClothEdgeBounds->value());
    config.swarm.shared.duration = detail::clamp_float(values.m_globalSwarmDuration->value(), 0.0F);
    config.swarm.shared.loneWindowSides = detail::parse_lone_window_sides(values.m_globalSwarmLoneWindowSides->value()).value_or(Flags<LoneWindowSides>{15});
    config.bubble.shared.duration = detail::clamp_float(values.m_globalBubbleDuration->value(), 0.0F);
    config.smoke.shared.duration = detail::clamp_float(values.m_globalSmokeDuration->value(), 0.0F);
    config.smoke.shared.direction = detail::parse_direction(values.m_globalSmokeDirection->value());
    config.liquid.shared.side = detail::parse_side(values.m_globalLiquidSide->value());
    config.liquid.shared.splash = values.m_globalLiquidSplash->value();
    config.cloth.shared.side = detail::parse_side(values.m_globalClothSide->value());
    config.workspace.enabled = values.m_workspaceEnabled->value();
    config.workspace.style = detail::parse_workspace_style(values.m_workspaceStyle->value());
    config.workspace.effect = values.m_workspaceEffect->value();
    config.workspace.effectParameters = values.m_workspaceEffectParameters->value();
    config.workspace.effectDuration = detail::clamp_float(values.m_workspaceEffectDuration->value(), 0.0F, 60000.0F);
    config.workspace.rotation.backend = detail::parse_rotation_backend(values.m_workspaceRotationBackend->value());
    config.workspace.planetHop.backend = detail::parse_planet_hop_backend(values.m_workspacePlanetHopBackend->value());
    config.workspace.cube.backend = detail::parse_cube_backend(values.m_workspaceCubeBackend->value());
    config.workspace.lava.backend = detail::parse_lava_backend(values.m_workspaceLavaBackend->value());
    config.workspace.rotation.duration = detail::clamp_float(values.m_workspaceRotationDuration->value(), 0.0F);
    config.workspace.rotation.curve = values.m_workspaceRotationCurve->value();
    config.workspace.rotation.gapFillStyle = detail::parse_rotation_gap_fill_style(values.m_workspaceRotationGapFillStyle->value());
    config.workspace.rotation.gapFillColor = static_cast<std::uint32_t>(values.m_workspaceRotationGapFillColor->value());
    config.workspace.rotation.gapFillBlur = detail::clamp_float(values.m_workspaceRotationGapFillBlur->value(), 0.0F, 64.0F);
    config.workspace.rotation.keepOverlaysStatic = values.m_workspaceRotationKeepOverlaysStatic->value();
    config.workspace.planetHop.windowMode = detail::parse_planet_hop_window_mode(values.m_workspacePlanetHopWindowMode->value());
    config.workspace.planetHop.overlayMode = detail::parse_planet_hop_overlay_mode(values.m_workspacePlanetHopOverlayMode->value());
    config.workspace.planetHop.planetLayout = detail::parse_planet_hop_planet_layout(values.m_workspacePlanetHopPlanetLayout->value());
    config.workspace.planetHop.duration = detail::clamp_float(values.m_workspacePlanetHopDuration->value(), 0.0F);
    config.workspace.planetHop.curve = values.m_workspacePlanetHopCurve->value();
    config.workspace.planetHop.liveBoundary = detail::clamp_float(values.m_workspacePlanetHopLiveBoundary->value(), 0.08F, 0.35F);
    config.workspace.planetHop.samplingQuality = detail::clamp_int(values.m_workspacePlanetHopSamplingQuality->value(), 0, 2);
    config.workspace.planetHop.planetSize = detail::clamp_float(values.m_workspacePlanetHopPlanetSize->value(), 0.1F, 4.0F);
    config.workspace.planetHop.planetSeparation = detail::clamp_float(values.m_workspacePlanetHopPlanetSeparation->value(), 1.0F, 20.0F);
    config.workspace.planetHop.solarVerticalSpread = detail::clamp_float(values.m_workspacePlanetHopSolarVerticalSpread->value(), 0.0F, 2.0F);
    config.workspace.planetHop.solarBackgroundScale = detail::clamp_float(values.m_workspacePlanetHopSolarBackgroundScale->value(), 0.25F, 1.0F);
    config.workspace.planetHop.planetCoverage = detail::clamp_float(values.m_workspacePlanetHopPlanetCoverage->value(), 0.1F, 1.0F);
    config.workspace.planetHop.indirectBrightness = detail::clamp_float(values.m_workspacePlanetHopIndirectBrightness->value(), 0.0F, 1.0F);
    config.workspace.planetHop.elevation = detail::clamp_float(values.m_workspacePlanetHopElevation->value(), 0.0F, 1.0F);
    config.workspace.planetHop.fade = detail::clamp_float(values.m_workspacePlanetHopFade->value(), 0.0F, 1.0F);
    config.workspace.planetHop.rotationEnabled = values.m_workspacePlanetHopRotationEnabled->value();
    config.workspace.planetHop.rotationLimit = detail::clamp_float(values.m_workspacePlanetHopRotationLimit->value(), 0.0F, 3.14F);
    config.workspace.planetHop.starsEnabled = values.m_workspacePlanetHopStarsEnabled->value();
    config.workspace.planetHop.starDensity = detail::clamp_float(values.m_workspacePlanetHopStarDensity->value(), 0.0F, 1.0F);
    config.workspace.planetHop.starParallax = detail::clamp_float(values.m_workspacePlanetHopStarParallax->value(), 0.0F, 2.0F);
    config.workspace.planetHop.atmosphereEnabled = values.m_workspacePlanetHopAtmosphereEnabled->value();
    config.workspace.planetHop.atmosphereIntensity = detail::clamp_float(values.m_workspacePlanetHopAtmosphereIntensity->value(), 0.0F, 1.0F);
    config.workspace.planetHop.atmosphereThickness = detail::clamp_float(values.m_workspacePlanetHopAtmosphereThickness->value(), 0.0F, 1.0F);
    config.workspace.planetHop.lightingEnabled = values.m_workspacePlanetHopLightingEnabled->value();
    config.workspace.planetHop.lightDirectionX = detail::clamp_float(values.m_workspacePlanetHopLightDirectionX->value(), -1.0F, 1.0F);
    config.workspace.planetHop.lightDirectionY = detail::clamp_float(values.m_workspacePlanetHopLightDirectionY->value(), -1.0F, 1.0F);
    config.workspace.planetHop.lightDirectionZ = detail::clamp_float(values.m_workspacePlanetHopLightDirectionZ->value(), -1.0F, 1.0F);
    config.workspace.planetHop.nightBrightness = detail::clamp_float(values.m_workspacePlanetHopNightBrightness->value(), 0.0F, 1.0F);
    config.workspace.planetHop.cloudsEnabled = values.m_workspacePlanetHopCloudsEnabled->value();
    config.workspace.planetHop.cloudCoverage = detail::clamp_float(values.m_workspacePlanetHopCloudCoverage->value(), 0.0F, 1.0F);
    config.workspace.planetHop.cloudOpacity = detail::clamp_float(values.m_workspacePlanetHopCloudOpacity->value(), 0.0F, 1.0F);
    config.workspace.planetHop.cloudSpeed = detail::clamp_float(values.m_workspacePlanetHopCloudSpeed->value(), 0.0F, 1.0F);
    config.workspace.planetHop.depthEnabled = values.m_workspacePlanetHopDepthEnabled->value();
    config.workspace.planetHop.depthStrength = detail::clamp_float(values.m_workspacePlanetHopDepthStrength->value(), 0.0F, 0.5F);
    config.workspace.planetHop.depthSource = values.m_workspacePlanetHopDepthSource->value();
    config.workspace.cube.variant = detail::parse_cube_variant(values.m_workspaceCubeVariant->value());
    config.workspace.cube.duration = detail::clamp_float(values.m_workspaceCubeDuration->value(), 0.0F);
    config.workspace.cube.curve = values.m_workspaceCubeCurve->value();
    config.workspace.cube.solid.cubeTilt = detail::clamp_float(values.m_workspaceCubeSolidCubeTilt->value(), -20.0F, 20.0F);
    config.workspace.cube.solid.zoom = detail::clamp_float(values.m_workspaceCubeSolidZoom->value(), 0.0F, 1.0F);
    config.workspace.cube.insideOut.cubeTilt = detail::clamp_float(values.m_workspaceCubeInsideOutCubeTilt->value(), -20.0F, 20.0F);
    config.workspace.cube.insideOut.zoom = detail::clamp_float(values.m_workspaceCubeInsideOutZoom->value(), 0.0F, 1.0F);
    config.workspace.lava.variant = detail::parse_lava_variant(values.m_workspaceLavaVariant->value());
    config.workspace.lava.windowBehavior = detail::parse_lava_window_behavior(values.m_workspaceLavaWindowBehavior->value());
    config.workspace.lava.viscosity = detail::clamp_float(values.m_workspaceLavaViscosity->value(), 0.0F, 1.0F);
    config.workspace.lava.coolingRate = detail::clamp_float(values.m_workspaceLavaCoolingRate->value(), 0.0F, 1.0F);
    config.workspace.lava.crustAmount = detail::clamp_float(values.m_workspaceLavaCrustAmount->value(), 0.0F, 1.0F);
    config.workspace.lava.glowIntensity = detail::clamp_float(values.m_workspaceLavaGlowIntensity->value(), 0.0F, 1.0F);
    config.workspace.lava.detailPreservation = detail::clamp_float(values.m_workspaceLavaDetailPreservation->value(), 0.0F, 1.0F);
    config.workspace.lava.trailSmear = detail::clamp_float(values.m_workspaceLavaTrailSmear->value(), 0.0F, 1.0F);
    config.workspace.lava.edgeDrip = detail::clamp_float(values.m_workspaceLavaEdgeDrip->value(), 0.0F, 1.0F);
    config.workspace.lava.ashAmount = detail::clamp_float(values.m_workspaceLavaAshAmount->value(), 0.0F, 1.0F);
    config.workspace.lava.coolingFlow.leadingBulge = detail::clamp_float(values.m_workspaceLavaCoolingFlowLeadingBulge->value(), 0.0F, 1.0F);
    config.workspace.lava.coolingFlow.trailingStretch = detail::clamp_float(values.m_workspaceLavaCoolingFlowTrailingStretch->value(), 0.0F, 1.0F);
    config.workspace.lava.coolingFlow.moltenTurbulence = detail::clamp_float(values.m_workspaceLavaCoolingFlowMoltenTurbulence->value(), 0.0F, 1.0F);
    config.workspace.lava.basaltFlow.crustThickness = detail::clamp_float(values.m_workspaceLavaBasaltFlowCrustThickness->value(), 0.0F, 1.0F);
    config.workspace.lava.basaltFlow.fissureWidth = detail::clamp_float(values.m_workspaceLavaBasaltFlowFissureWidth->value(), 0.0F, 1.0F);
    config.workspace.lava.basaltFlow.emberVisibility = detail::clamp_float(values.m_workspaceLavaBasaltFlowEmberVisibility->value(), 0.0F, 1.0F);
    config.workspace.lava.basaltFlow.massDensity = detail::clamp_float(values.m_workspaceLavaBasaltFlowMassDensity->value(), 0.0F, 1.0F);
    config.workspace.lava.pahoehoe.ropeStrength = detail::clamp_float(values.m_workspaceLavaPahoehoeRopeStrength->value(), 0.0F, 1.0F);
    config.workspace.lava.pahoehoe.foldScale = detail::clamp_float(values.m_workspaceLavaPahoehoeFoldScale->value(), 0.0F, 1.0F);
    config.workspace.lava.pahoehoe.rippleSpeed = detail::clamp_float(values.m_workspaceLavaPahoehoeRippleSpeed->value(), 0.0F, 1.0F);
    config.workspace.lava.pahoehoe.surfaceRoll = detail::clamp_float(values.m_workspaceLavaPahoehoeSurfaceRoll->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.plateSize = detail::clamp_float(values.m_workspaceLavaCrustPlatesPlateSize->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.plateRigidity = detail::clamp_float(values.m_workspaceLavaCrustPlatesPlateRigidity->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.seamGlow = detail::clamp_float(values.m_workspaceLavaCrustPlatesSeamGlow->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.plateDrift = detail::clamp_float(values.m_workspaceLavaCrustPlatesPlateDrift->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.plateCompression = detail::clamp_float(values.m_workspaceLavaCrustPlatesPlateCompression->value(), 0.0F, 1.0F);
    config.workspace.lava.crustPlates.submeltVisibility = detail::clamp_float(values.m_workspaceLavaCrustPlatesSubmeltVisibility->value(), 0.0F, 1.0F);
    config.wallpaper.effect = values.m_wallpaperEffect->value();
    config.wallpaper.effectParameters = values.m_wallpaperEffectParameters->value();
    config.wallpaper.effectDuration = detail::clamp_int(values.m_wallpaperEffectDuration->value(), 0, 60000);
    config.wallpaper.sourceNamespace = values.m_wallpaperSourceNamespace->value();
    config.enabled = values.m_enabled->value();
    config.duringWorkspaceSwitch = values.m_duringWorkspaceSwitch->value();
    config.style = detail::parse_style(values.m_style->value());
    config.open.effect = values.m_openEffect->value();
    config.close.effect = values.m_closeEffect->value();
    config.open.effectParameters = values.m_openEffectParameters->value();
    config.close.effectParameters = values.m_closeEffectParameters->value();
    config.open.effectDuration = detail::clamp_float(values.m_openEffectDuration->value(), 0.0F, 60000.0F);
    config.close.effectDuration = detail::clamp_float(values.m_closeEffectDuration->value(), 0.0F, 60000.0F);
    config.move.shared.effect = values.m_moveEffect->value();
    config.move.shared.effectParameters = values.m_moveEffectParameters->value();
    config.move.shared.effectDuration = detail::clamp_float(values.m_moveEffectDuration->value(), 0.0F, 60000.0F);
    config.resize.shared.effect = values.m_resizeEffect->value();
    config.resize.shared.effectParameters = values.m_resizeEffectParameters->value();
    config.resize.shared.effectDuration = detail::clamp_float(values.m_resizeEffectDuration->value(), 0.0F, 60000.0F);
    config.liquid.open.backend = detail::parse_backend((values.m_liquidOpenBackendSet.setByUser() || !values.m_globalLiquidBackendSet.setByUser() ? values.m_liquidOpenBackend->value() : values.m_globalLiquidBackend->value()));
    config.liquid.close.backend = detail::parse_backend((values.m_liquidCloseBackendSet.setByUser() || !values.m_globalLiquidBackendSet.setByUser() ? values.m_liquidCloseBackend->value() : values.m_globalLiquidBackend->value()));
    config.liquid.movement.backend = detail::parse_backend((values.m_liquidMovementBackendSet.setByUser() || !values.m_globalLiquidBackendSet.setByUser() ? values.m_liquidMovementBackend->value() : values.m_globalLiquidBackend->value()));
    config.paper.open.backend = detail::parse_backend((values.m_paperOpenBackendSet.setByUser() || !values.m_globalPaperBackendSet.setByUser() ? values.m_paperOpenBackend->value() : values.m_globalPaperBackend->value()));
    config.paper.close.backend = detail::parse_backend((values.m_paperCloseBackendSet.setByUser() || !values.m_globalPaperBackendSet.setByUser() ? values.m_paperCloseBackend->value() : values.m_globalPaperBackend->value()));
    config.cloth.open.backend = detail::parse_backend((values.m_clothOpenBackendSet.setByUser() || !values.m_globalClothBackendSet.setByUser() ? values.m_clothOpenBackend->value() : values.m_globalClothBackend->value()));
    config.cloth.close.backend = detail::parse_backend((values.m_clothCloseBackendSet.setByUser() || !values.m_globalClothBackendSet.setByUser() ? values.m_clothCloseBackend->value() : values.m_globalClothBackend->value()));
    config.cloth.movement.backend = detail::parse_backend((values.m_clothMovementBackendSet.setByUser() || !values.m_globalClothBackendSet.setByUser() ? values.m_clothMovementBackend->value() : values.m_globalClothBackend->value()));
    config.bubble.open.backend = detail::parse_backend((values.m_bubbleOpenBackendSet.setByUser() || !values.m_globalBubbleBackendSet.setByUser() ? values.m_bubbleOpenBackend->value() : values.m_globalBubbleBackend->value()));
    config.bubble.close.backend = detail::parse_backend((values.m_bubbleCloseBackendSet.setByUser() || !values.m_globalBubbleBackendSet.setByUser() ? values.m_bubbleCloseBackend->value() : values.m_globalBubbleBackend->value()));
    config.bubble.movement.backend = detail::parse_backend((values.m_bubbleMovementBackendSet.setByUser() || !values.m_globalBubbleBackendSet.setByUser() ? values.m_bubbleMovementBackend->value() : values.m_globalBubbleBackend->value()));
    config.smoke.open.backend = detail::parse_backend((values.m_smokeOpenBackendSet.setByUser() || !values.m_globalSmokeBackendSet.setByUser() ? values.m_smokeOpenBackend->value() : values.m_globalSmokeBackend->value()));
    config.smoke.close.backend = detail::parse_backend((values.m_smokeCloseBackendSet.setByUser() || !values.m_globalSmokeBackendSet.setByUser() ? values.m_smokeCloseBackend->value() : values.m_globalSmokeBackend->value()));
    config.smoke.movement.backend = detail::parse_backend((values.m_smokeMovementBackendSet.setByUser() || !values.m_globalSmokeBackendSet.setByUser() ? values.m_smokeMovementBackend->value() : values.m_globalSmokeBackend->value()));
    config.burn.open.backend = detail::parse_backend((values.m_burnOpenBackendSet.setByUser() || !values.m_globalBurnBackendSet.setByUser() ? values.m_burnOpenBackend->value() : values.m_globalBurnBackend->value()));
    config.burn.close.backend = detail::parse_backend((values.m_burnCloseBackendSet.setByUser() || !values.m_globalBurnBackendSet.setByUser() ? values.m_burnCloseBackend->value() : values.m_globalBurnBackend->value()));
    config.burn.movement.backend = detail::parse_backend((values.m_burnMovementBackendSet.setByUser() || !values.m_globalBurnBackendSet.setByUser() ? values.m_burnMovementBackend->value() : values.m_globalBurnBackend->value()));
    config.construction.open.duration = detail::clamp_float((values.m_openConstructionDurationSet.setByUser() || !values.m_globalConstructionDurationSet.setByUser() ? values.m_openConstructionDuration->value() : values.m_globalConstructionDuration->value()), 0.0F);
    config.construction.close.duration = detail::clamp_float((values.m_closeConstructionDurationSet.setByUser() || !values.m_globalConstructionDurationSet.setByUser() ? values.m_closeConstructionDuration->value() : values.m_globalConstructionDuration->value()), 0.0F);
    config.construction.shared.workerSize = detail::clamp_float(values.m_constructionWorkerSize->value(), 0.0F, 2.0F);
    config.burn.shared.variation = detail::clamp_float(values.m_burnVariation->value(), 0.0F, 1.0F);
    config.burn.shared.fragmentDensity = detail::clamp_float(values.m_burnFragmentDensity->value(), 0.0F, 1.0F);
    config.burn.shared.emberDensity = detail::clamp_float(values.m_burnEmberDensity->value(), 0.0F, 1.0F);
    config.burn.shared.windDirection = detail::clamp_float(values.m_burnWindDirection->value(), 0.0F, 360.0F);
    config.burn.shared.windStrength = detail::clamp_float(values.m_burnWindStrength->value(), 0.0F, 1000.0F);
    config.burn.shared.gravityStrength = detail::clamp_float(values.m_burnGravityStrength->value(), 0.0F, 1800.0F);
    config.burn.shared.scorchLifetime = detail::clamp_float(values.m_burnScorchLifetime->value(), 0.0F, 10.0F);
    config.burn.shared.healingDuration = detail::clamp_float(values.m_burnHealingDuration->value(), 0.1F, 10.0F);
    config.burn.movement.smokeDensity = detail::clamp_float(values.m_burnMovementSmokeDensity->value(), 0.0F, 1.0F);
    config.burn.open.duration = detail::clamp_float((values.m_openBurnDurationSet.setByUser() || !values.m_globalBurnDurationSet.setByUser() ? values.m_openBurnDuration->value() : values.m_globalBurnDuration->value()), 0.0F);
    config.burn.close.duration = detail::clamp_float((values.m_closeBurnDurationSet.setByUser() || !values.m_globalBurnDurationSet.setByUser() ? values.m_closeBurnDuration->value() : values.m_globalBurnDuration->value()), 0.0F);
    config.burn.close.closingStyle = detail::parse_closing_style(values.m_burnClosingStyle->value());
    config.burn.close.debrisDirection = detail::parse_debris_direction(values.m_burnDebrisDirection->value());
    config.burn.close.curlIntensity = detail::clamp_float(values.m_burnCurlIntensity->value(), 0.0F, 1.0F);
    config.paper.shared.stiffness = detail::clamp_float(values.m_paperStiffness->value(), 0.0F, 1.0F);
    config.paper.shared.inertia = detail::clamp_float(values.m_paperInertia->value(), 0.0F, 1.0F);
    config.paper.shared.settleDamping = detail::clamp_float(values.m_paperSettleDamping->value(), 0.0F, 1.0F);
    config.paper.move.style = detail::parse_paper_move_style(values.m_paperMoveStyle->value());
    config.paper.move.flutter.airResistance = detail::clamp_float(values.m_paperFlutterAirResistance->value(), 0.0F, 1.0F);
    config.paper.move.flutter.intensity = detail::clamp_float(values.m_paperFlutterIntensity->value(), 0.0F, 1.0F);
    config.paper.move.flutter.frequency = detail::clamp_float(values.m_paperFlutterFrequency->value(), 0.1F, 4.0F);
    config.paper.move.flutter.lift = detail::clamp_float(values.m_paperFlutterLift->value(), 0.0F, 1.0F);
    config.paper.move.flutter.torsion = detail::clamp_float(values.m_paperFlutterTorsion->value(), 0.0F, 1.0F);
    config.paper.move.glide.friction = detail::clamp_float(values.m_paperGlideFriction->value(), 0.0F, 1.0F);
    config.paper.move.glide.cornerLift = detail::clamp_float(values.m_paperGlideCornerLift->value(), 0.0F, 1.0F);
    config.paper.move.glide.edgeCurl = detail::clamp_float(values.m_paperGlideEdgeCurl->value(), 0.0F, 1.0F);
    config.paper.move.glide.shadowSeparation = detail::clamp_float(values.m_paperGlideShadowSeparation->value(), 0.0F, 1.0F);
    config.paper.resize.foldIntensity = detail::clamp_float(values.m_paperResizeFoldIntensity->value(), 0.0F, 1.0F);
    config.paper.resize.curlIntensity = detail::clamp_float(values.m_paperResizeCurlIntensity->value(), 0.0F, 1.0F);
    config.paper.resize.creaseDensity = detail::clamp_float(values.m_paperResizeCreaseDensity->value(), 0.0F, 1.0F);
    config.swarm.shared.sprite = values.m_swarmSprite->value();
    config.swarm.shared.count = detail::clamp_int(values.m_swarmCount->value(), 1, 400);
    config.swarm.shared.speed = detail::clamp_float(values.m_swarmSpeed->value(), 100.0F, 6000.0F);
    config.swarm.shared.stagger = detail::clamp_float(values.m_swarmStagger->value(), 0.0F, 3.0F);
    config.swarm.shared.cohesion = detail::clamp_float(values.m_swarmCohesion->value(), 0.0F, 1.0F);
    config.swarm.shared.separation = detail::clamp_float(values.m_swarmSeparation->value(), 0.0F, 1.0F);
    config.swarm.shared.agility = detail::clamp_float(values.m_swarmAgility->value(), 0.0F, 1.0F);
    config.swarm.shared.settling = detail::clamp_float(values.m_swarmSettling->value(), 0.0F, 1.0F);
    config.swarm.shared.wander = detail::clamp_float(values.m_swarmWander->value(), 0.0F, 1.0F);
    config.swarm.shared.variation = detail::clamp_float(values.m_swarmVariation->value(), 0.0F, 1.0F);
    config.smoke.shared.color = static_cast<std::uint32_t>(values.m_smokeColor->value());
    config.smoke.shared.density = detail::clamp_float(values.m_smokeDensity->value(), 0.25F, 2.0F);
    config.smoke.shared.variation = detail::clamp_float(values.m_smokeVariation->value(), 0.0F, 1.0F);
    config.movement.enabled = values.m_movementEnabled->value();
    config.movement.workspaceMovement = values.m_workspaceMovement->value();
    config.construction.movement.variant = detail::parse_variant(values.m_movementConstructionVariant->value());
    config.liquid.movement.strength = detail::clamp_float((values.m_movementLiquidStrengthSet.setByUser() || !values.m_globalLiquidStrengthSet.setByUser() ? values.m_movementLiquidStrength->value() : values.m_globalLiquidStrength->value()), 0.0F, 1.5F);
    config.liquid.movement.viscosity = detail::clamp_float((values.m_viscositySet.setByUser() || !values.m_globalLiquidViscositySet.setByUser() ? values.m_viscosity->value() : values.m_globalLiquidViscosity->value()), 0.0F, 1.0F);
    config.liquid.movement.elasticity = detail::clamp_float((values.m_elasticitySet.setByUser() || !values.m_globalLiquidElasticitySet.setByUser() ? values.m_elasticity->value() : values.m_globalLiquidElasticity->value()), 0.0F, 1.0F);
    config.liquid.movement.momentum = detail::clamp_float((values.m_momentumSet.setByUser() || !values.m_globalLiquidMomentumSet.setByUser() ? values.m_momentum->value() : values.m_globalLiquidMomentum->value()), 0.0F, 1.0F);
    config.liquid.movement.variation = detail::clamp_float((values.m_variationSet.setByUser() || !values.m_globalLiquidVariationSet.setByUser() ? values.m_variation->value() : values.m_globalLiquidVariation->value()), 0.0F, 1.0F);
    config.cloth.movement.strength = detail::clamp_float((values.m_movementClothStrengthSet.setByUser() || !values.m_globalClothStrengthSet.setByUser() ? values.m_movementClothStrength->value() : values.m_globalClothStrength->value()), 0.0F, 1.5F);
    config.cloth.movement.springiness = detail::clamp_float((values.m_movementClothSpringinessSet.setByUser() || !values.m_globalClothSpringinessSet.setByUser() ? values.m_movementClothSpringiness->value() : values.m_globalClothSpringiness->value()), 0.0F, 1.0F);
    config.cloth.movement.gravity = detail::clamp_float((values.m_movementClothGravitySet.setByUser() || !values.m_globalClothGravitySet.setByUser() ? values.m_movementClothGravity->value() : values.m_globalClothGravity->value()), 0.0F, 3.0F);
    config.cloth.movement.flutter = detail::clamp_float((values.m_movementClothFlutterSet.setByUser() || !values.m_globalClothFlutterSet.setByUser() ? values.m_movementClothFlutter->value() : values.m_globalClothFlutter->value()), 0.0F, 1.0F);
    config.cloth.movement.shading = detail::clamp_float((values.m_movementClothShadingSet.setByUser() || !values.m_globalClothShadingSet.setByUser() ? values.m_movementClothShading->value() : values.m_globalClothShading->value()), 0.0F, 1.0F);
    config.cloth.movement.shine = detail::clamp_float((values.m_movementClothShineSet.setByUser() || !values.m_globalClothShineSet.setByUser() ? values.m_movementClothShine->value() : values.m_globalClothShine->value()), 0.0F, 1.0F);
    config.cloth.movement.variation = detail::clamp_float((values.m_movementClothVariationSet.setByUser() || !values.m_globalClothVariationSet.setByUser() ? values.m_movementClothVariation->value() : values.m_globalClothVariation->value()), 0.0F, 1.0F);
    config.bubble.movement.strength = detail::clamp_float((values.m_movementBubbleStrengthSet.setByUser() || !values.m_globalBubbleStrengthSet.setByUser() ? values.m_movementBubbleStrength->value() : values.m_globalBubbleStrength->value()), 0.0F, 1.5F);
    config.bubble.movement.microbubbles = detail::clamp_float((values.m_movementBubbleMicrobubblesSet.setByUser() || !values.m_globalBubbleMicrobubblesSet.setByUser() ? values.m_movementBubbleMicrobubbles->value() : values.m_globalBubbleMicrobubbles->value()), 0.0F, 1.0F);
    config.bubble.movement.trail = detail::clamp_float((values.m_movementBubbleTrailSet.setByUser() || !values.m_globalBubbleTrailSet.setByUser() ? values.m_movementBubbleTrail->value() : values.m_globalBubbleTrail->value()), 0.0F, 1.0F);
    config.bubble.movement.shape = detail::parse_shape((values.m_movementBubbleShapeSet.setByUser() || !values.m_globalBubbleShapeSet.setByUser() ? values.m_movementBubbleShape->value() : values.m_globalBubbleShape->value()));
    config.bubble.movement.roundness = detail::clamp_float((values.m_movementBubbleRoundnessSet.setByUser() || !values.m_globalBubbleRoundnessSet.setByUser() ? values.m_movementBubbleRoundness->value() : values.m_globalBubbleRoundness->value()), 0.0F, 1.0F);
    config.bubble.movement.shapeSpeed = detail::clamp_float((values.m_movementBubbleShapeSpeedSet.setByUser() || !values.m_globalBubbleShapeSpeedSet.setByUser() ? values.m_movementBubbleShapeSpeed->value() : values.m_globalBubbleShapeSpeed->value()), 100.0F, 6000.0F);
    config.bubble.movement.transparency = detail::clamp_float((values.m_movementBubbleTransparencySet.setByUser() || !values.m_globalBubbleTransparencySet.setByUser() ? values.m_movementBubbleTransparency->value() : values.m_globalBubbleTransparency->value()), 0.0F, 1.0F);
    config.smoke.movement.strength = detail::clamp_float((values.m_movementSmokeStrengthSet.setByUser() || !values.m_globalSmokeStrengthSet.setByUser() ? values.m_movementSmokeStrength->value() : values.m_globalSmokeStrength->value()), 0.0F, 1.5F);
    config.smoke.movement.turbulence = detail::clamp_float((values.m_movementSmokeTurbulenceSet.setByUser() || !values.m_globalSmokeTurbulenceSet.setByUser() ? values.m_movementSmokeTurbulence->value() : values.m_globalSmokeTurbulence->value()), 0.0F, 1.0F);
    config.smoke.movement.trail = detail::clamp_float((values.m_movementSmokeTrailSet.setByUser() || !values.m_globalSmokeTrailSet.setByUser() ? values.m_movementSmokeTrail->value() : values.m_globalSmokeTrail->value()), 0.0F, 1.0F);
    config.smoke.movement.dragFollow = detail::clamp_float(values.m_movementSmokeDragFollow->value(), 0.0F, 1.0F);
    config.smoke.movement.trailLength = detail::clamp_float(values.m_movementSmokeTrailLength->value(), 0.0F, 2400.0F);
    config.smoke.movement.trailLifetime = detail::clamp_float(values.m_movementSmokeTrailLifetime->value(), 0.0F, 4000.0F);
    config.smoke.movement.trailThickness = detail::clamp_float(values.m_movementSmokeTrailThickness->value(), 0.25F, 2.5F);
    config.smoke.movement.reform = detail::clamp_float(values.m_movementSmokeReform->value(), 0.15F, 1.5F);
    config.smoke.movement.settleSpeed = detail::clamp_float(values.m_movementSmokeSettleSpeed->value(), 0.1F, 2.0F);
    config.smoke.movement.mass = detail::clamp_float(values.m_movementSmokeMass->value(), 0.15F, 1.0F);
    config.smoke.movement.roundness = detail::clamp_float(values.m_movementSmokeRoundness->value(), 0.0F, 1.0F);
    config.open.enabled = values.m_openEnabled->value();
    config.liquid.open.duration = (values.m_openLiquidDurationSet.setByUser() || values.m_globalLiquidDurationSet.setByUser() ? detail::clamp_float((values.m_openLiquidDurationSet.setByUser() || !values.m_globalLiquidDurationSet.setByUser() ? values.m_openLiquidDuration->value() : values.m_globalLiquidDuration->value()), 0.0F) : -1.0);
    config.liquid.open.strength = detail::clamp_float((values.m_openLiquidStrengthSet.setByUser() || !values.m_globalLiquidStrengthSet.setByUser() ? values.m_openLiquidStrength->value() : values.m_globalLiquidStrength->value()), 0.0F, 1.5F);
    config.liquid.open.color = static_cast<std::uint32_t>((values.m_openLiquidColorSet.setByUser() || !values.m_globalLiquidColorSet.setByUser() ? values.m_openLiquidColor->value() : values.m_globalLiquidColor->value()));
    config.liquid.open.defaultAnimationEdge = detail::parse_default_animation_edge((values.m_openDefaultAnimationEdgeSet.setByUser() || !values.m_globalLiquidDefaultAnimationEdgeSet.setByUser() ? values.m_openDefaultAnimationEdge->value() : values.m_globalLiquidDefaultAnimationEdge->value()));
    config.liquid.open.edgeBounds = detail::parse_edge_bounds((values.m_edgeBoundsSet.setByUser() || !values.m_globalLiquidEdgeBoundsSet.setByUser() ? values.m_edgeBounds->value() : values.m_globalLiquidEdgeBounds->value()));
    config.liquid.open.emergeDrag = detail::clamp_float((values.m_emergeDragSet.setByUser() || !values.m_globalLiquidEmergeDragSet.setByUser() ? values.m_emergeDrag->value() : values.m_globalLiquidEmergeDrag->value()), 0.0F, 1.0F);
    config.liquid.open.elasticity = detail::clamp_float((values.m_openElasticitySet.setByUser() || !values.m_globalLiquidElasticitySet.setByUser() ? values.m_openElasticity->value() : values.m_globalLiquidElasticity->value()), 0.0F, 1.0F);
    config.liquid.open.momentum = detail::clamp_float((values.m_openMomentumSet.setByUser() || !values.m_globalLiquidMomentumSet.setByUser() ? values.m_openMomentum->value() : values.m_globalLiquidMomentum->value()), 0.0F, 1.0F);
    config.paper.open.duration = detail::clamp_float((values.m_openPaperDurationSet.setByUser() || !values.m_globalPaperDurationSet.setByUser() ? values.m_openPaperDuration->value() : values.m_globalPaperDuration->value()), 0.0F);
    config.paper.open.crumpliness = detail::clamp_float((values.m_openPaperCrumplinessSet.setByUser() || !values.m_globalPaperCrumplinessSet.setByUser() ? values.m_openPaperCrumpliness->value() : values.m_globalPaperCrumpliness->value()), 0.0F, 1.0F);
    config.paper.open.shading = detail::clamp_float((values.m_openPaperShadingSet.setByUser() || !values.m_globalPaperShadingSet.setByUser() ? values.m_openPaperShading->value() : values.m_globalPaperShading->value()), 0.0F, 1.0F);
    config.paper.open.variation = detail::clamp_float((values.m_openPaperVariationSet.setByUser() || !values.m_globalPaperVariationSet.setByUser() ? values.m_openPaperVariation->value() : values.m_globalPaperVariation->value()), 0.0F, 1.0F);
    config.paper.open.foldDensity = detail::clamp_float((values.m_openPaperFoldDensitySet.setByUser() || !values.m_globalPaperFoldDensitySet.setByUser() ? values.m_openPaperFoldDensity->value() : values.m_globalPaperFoldDensity->value()), 0.0F, 1.0F);
    config.paper.open.paperStiffness = detail::clamp_float((!values.m_openPaperStiffnessSet.setByUser() && !values.m_globalPaperPaperStiffnessSet.setByUser() && values.m_paperStiffnessSet.setByUser() ? values.m_paperStiffness->value() : (values.m_openPaperStiffnessSet.setByUser() || !values.m_globalPaperPaperStiffnessSet.setByUser() ? values.m_openPaperStiffness->value() : values.m_globalPaperPaperStiffness->value())), 0.0F, 1.0F);
    config.paper.open.crumpleSize = detail::clamp_float((values.m_openPaperCrumpleSizeSet.setByUser() || !values.m_globalPaperCrumpleSizeSet.setByUser() ? values.m_openPaperCrumpleSize->value() : values.m_globalPaperCrumpleSize->value()), 0.1F, 0.45F);
    config.paper.open.crumpleOrigin = detail::parse_crumple_origin((values.m_openPaperCrumpleOriginSet.setByUser() || !values.m_globalPaperCrumpleOriginSet.setByUser() ? values.m_openPaperCrumpleOrigin->value() : values.m_globalPaperCrumpleOrigin->value()));
    config.paper.open.forceDirection = detail::parse_force_direction((values.m_openPaperForceDirectionSet.setByUser() || !values.m_globalPaperForceDirectionSet.setByUser() ? values.m_openPaperForceDirection->value() : values.m_globalPaperForceDirection->value()));
    config.paper.open.rotationIntensity = detail::clamp_float((values.m_openPaperRotationIntensitySet.setByUser() || !values.m_globalPaperRotationIntensitySet.setByUser() ? values.m_openPaperRotationIntensity->value() : values.m_globalPaperRotationIntensity->value()), 0.0F, 1.0F);
    config.paper.open.unfoldTension = detail::clamp_float(values.m_openPaperUnfoldTension->value(), 0.0F, 1.0F);
    config.paper.open.settling = detail::clamp_float((!values.m_openPaperSettlingSet.setByUser() && !values.m_globalPaperSettlingSet.setByUser() && values.m_paperSettleDampingSet.setByUser() ? values.m_paperSettleDamping->value() : (values.m_openPaperSettlingSet.setByUser() || !values.m_globalPaperSettlingSet.setByUser() ? values.m_openPaperSettling->value() : values.m_globalPaperSettling->value())), 0.0F, 1.0F);
    config.paper.open.creasePersistence = detail::clamp_float(values.m_openPaperCreasePersistence->value(), 0.0F, 1.0F);
    config.paper.open.simulationQuality = detail::parse_simulation_quality((values.m_openPaperSimulationQualitySet.setByUser() || !values.m_globalPaperSimulationQualitySet.setByUser() ? values.m_openPaperSimulationQuality->value() : values.m_globalPaperSimulationQuality->value()));
    config.cloth.open.duration = detail::clamp_float((values.m_openClothDurationSet.setByUser() || !values.m_globalClothDurationSet.setByUser() ? values.m_openClothDuration->value() : values.m_globalClothDuration->value()), 0.0F);
    config.cloth.open.defaultAnimationEdge = detail::parse_default_animation_edge((values.m_openClothDefaultAnimationEdgeSet.setByUser() || !values.m_globalClothDefaultAnimationEdgeSet.setByUser() ? values.m_openClothDefaultAnimationEdge->value() : values.m_globalClothDefaultAnimationEdge->value()));
    config.cloth.open.edgeBounds = detail::parse_edge_bounds((values.m_openClothEdgeBoundsSet.setByUser() || !values.m_globalClothEdgeBoundsSet.setByUser() ? values.m_openClothEdgeBounds->value() : values.m_globalClothEdgeBounds->value()));
    config.cloth.open.flutter = detail::clamp_float((values.m_openClothFlutterSet.setByUser() || !values.m_globalClothFlutterSet.setByUser() ? values.m_openClothFlutter->value() : values.m_globalClothFlutter->value()), 0.0F, 1.0F);
    config.cloth.open.shading = detail::clamp_float((values.m_openClothShadingSet.setByUser() || !values.m_globalClothShadingSet.setByUser() ? values.m_openClothShading->value() : values.m_globalClothShading->value()), 0.0F, 1.0F);
    config.cloth.open.shine = detail::clamp_float((values.m_openClothShineSet.setByUser() || !values.m_globalClothShineSet.setByUser() ? values.m_openClothShine->value() : values.m_globalClothShine->value()), 0.0F, 1.0F);
    config.cloth.open.variation = detail::clamp_float((values.m_openClothVariationSet.setByUser() || !values.m_globalClothVariationSet.setByUser() ? values.m_openClothVariation->value() : values.m_globalClothVariation->value()), 0.0F, 1.0F);
    config.swarm.open.duration = (values.m_openSwarmDurationSet.setByUser() || values.m_globalSwarmDurationSet.setByUser() ? detail::clamp_float((values.m_openSwarmDurationSet.setByUser() || !values.m_globalSwarmDurationSet.setByUser() ? values.m_openSwarmDuration->value() : values.m_globalSwarmDuration->value()), 0.0F) : -1.0);
    config.swarm.open.loneWindowSides = detail::parse_lone_window_sides((values.m_openSwarmLoneWindowSidesSet.setByUser() || !values.m_globalSwarmLoneWindowSidesSet.setByUser() ? values.m_openSwarmLoneWindowSides->value() : values.m_globalSwarmLoneWindowSides->value())).value_or(Flags<LoneWindowSides>{15});
    config.bubble.open.duration = detail::clamp_float((values.m_openBubbleDurationSet.setByUser() || !values.m_globalBubbleDurationSet.setByUser() ? values.m_openBubbleDuration->value() : values.m_globalBubbleDuration->value()), 0.0F);
    config.bubble.open.count = detail::clamp_int(values.m_openBubbleCount->value(), 0, 160);
    config.bubble.open.birthRate = detail::clamp_float(values.m_openBubbleBirthRate->value(), 0.25F, 2.0F);
    config.bubble.open.sizeVariation = detail::clamp_float(values.m_openBubbleSizeVariation->value(), 0.0F, 1.0F);
    config.bubble.open.growthVariation = detail::clamp_float(values.m_openBubbleGrowthVariation->value(), 0.0F, 1.0F);
    config.bubble.open.interaction = detail::clamp_float(values.m_openBubbleInteraction->value(), 0.25F, 2.0F);
    config.bubble.open.damping = detail::clamp_float(values.m_openBubbleDamping->value(), 0.5F, 2.0F);
    config.bubble.open.buoyancy = detail::clamp_float(values.m_openBubbleBuoyancy->value(), 0.0F, 2.0F);
    config.bubble.open.linger = detail::clamp_float(values.m_openBubbleLinger->value(), 0.0F, 1.0F);
    config.smoke.open.duration = detail::clamp_float((values.m_openSmokeDurationSet.setByUser() || !values.m_globalSmokeDurationSet.setByUser() ? values.m_openSmokeDuration->value() : values.m_globalSmokeDuration->value()), 0.0F);
    config.smoke.open.turbulence = detail::clamp_float((values.m_openSmokeTurbulenceSet.setByUser() || !values.m_globalSmokeTurbulenceSet.setByUser() ? values.m_openSmokeTurbulence->value() : values.m_globalSmokeTurbulence->value()), 0.0F, 1.0F);
    config.smoke.open.direction = detail::parse_direction((values.m_openSmokeDirectionSet.setByUser() || !values.m_globalSmokeDirectionSet.setByUser() ? values.m_openSmokeDirection->value() : values.m_globalSmokeDirection->value()));
    config.close.enabled = values.m_closeEnabled->value();
    config.liquid.close.duration = (values.m_closeLiquidDurationSet.setByUser() || values.m_globalLiquidDurationSet.setByUser() ? detail::clamp_float((values.m_closeLiquidDurationSet.setByUser() || !values.m_globalLiquidDurationSet.setByUser() ? values.m_closeLiquidDuration->value() : values.m_globalLiquidDuration->value()), 0.0F) : -1.0);
    config.liquid.close.strength = detail::clamp_float((values.m_closeLiquidStrengthSet.setByUser() || !values.m_globalLiquidStrengthSet.setByUser() ? values.m_closeLiquidStrength->value() : values.m_globalLiquidStrength->value()), 0.0F, 1.5F);
    config.liquid.close.color = static_cast<std::uint32_t>((values.m_closeLiquidColorSet.setByUser() || !values.m_globalLiquidColorSet.setByUser() ? values.m_closeLiquidColor->value() : values.m_globalLiquidColor->value()));
    config.liquid.close.defaultAnimationEdge = detail::parse_default_animation_edge((values.m_closeDefaultAnimationEdgeSet.setByUser() || !values.m_globalLiquidDefaultAnimationEdgeSet.setByUser() ? values.m_closeDefaultAnimationEdge->value() : values.m_globalLiquidDefaultAnimationEdge->value()));
    config.liquid.close.side = detail::parse_side((values.m_closeSideSet.setByUser() || !values.m_globalLiquidSideSet.setByUser() ? values.m_closeSide->value() : values.m_globalLiquidSide->value()));
    config.liquid.close.edgeBounds = detail::parse_edge_bounds((values.m_closeEdgeBoundsSet.setByUser() || !values.m_globalLiquidEdgeBoundsSet.setByUser() ? values.m_closeEdgeBounds->value() : values.m_globalLiquidEdgeBounds->value()));
    config.liquid.close.splash = (values.m_closeSplashSet.setByUser() || !values.m_globalLiquidSplashSet.setByUser() ? values.m_closeSplash->value() : values.m_globalLiquidSplash->value());
    config.liquid.close.elasticity = detail::clamp_float((values.m_closeElasticitySet.setByUser() || !values.m_globalLiquidElasticitySet.setByUser() ? values.m_closeElasticity->value() : values.m_globalLiquidElasticity->value()), 0.0F, 1.0F);
    config.liquid.close.momentum = detail::clamp_float((values.m_closeMomentumSet.setByUser() || !values.m_globalLiquidMomentumSet.setByUser() ? values.m_closeMomentum->value() : values.m_globalLiquidMomentum->value()), 0.0F, 1.0F);
    config.paper.close.duration = detail::clamp_float((values.m_closePaperDurationSet.setByUser() || !values.m_globalPaperDurationSet.setByUser() ? values.m_closePaperDuration->value() : values.m_globalPaperDuration->value()), 0.0F);
    config.paper.close.crumpliness = detail::clamp_float((values.m_closePaperCrumplinessSet.setByUser() || !values.m_globalPaperCrumplinessSet.setByUser() ? values.m_closePaperCrumpliness->value() : values.m_globalPaperCrumpliness->value()), 0.0F, 1.0F);
    config.paper.close.shading = detail::clamp_float((values.m_closePaperShadingSet.setByUser() || !values.m_globalPaperShadingSet.setByUser() ? values.m_closePaperShading->value() : values.m_globalPaperShading->value()), 0.0F, 1.0F);
    config.paper.close.variation = detail::clamp_float((values.m_closePaperVariationSet.setByUser() || !values.m_globalPaperVariationSet.setByUser() ? values.m_closePaperVariation->value() : values.m_globalPaperVariation->value()), 0.0F, 1.0F);
    config.paper.close.foldDensity = detail::clamp_float((values.m_closePaperFoldDensitySet.setByUser() || !values.m_globalPaperFoldDensitySet.setByUser() ? values.m_closePaperFoldDensity->value() : values.m_globalPaperFoldDensity->value()), 0.0F, 1.0F);
    config.paper.close.paperStiffness = detail::clamp_float((!values.m_closePaperStiffnessSet.setByUser() && !values.m_globalPaperPaperStiffnessSet.setByUser() && values.m_paperStiffnessSet.setByUser() ? values.m_paperStiffness->value() : (values.m_closePaperStiffnessSet.setByUser() || !values.m_globalPaperPaperStiffnessSet.setByUser() ? values.m_closePaperStiffness->value() : values.m_globalPaperPaperStiffness->value())), 0.0F, 1.0F);
    config.paper.close.crumpleSize = detail::clamp_float((values.m_closePaperCrumpleSizeSet.setByUser() || !values.m_globalPaperCrumpleSizeSet.setByUser() ? values.m_closePaperCrumpleSize->value() : values.m_globalPaperCrumpleSize->value()), 0.1F, 0.45F);
    config.paper.close.crumpleOrigin = detail::parse_crumple_origin((values.m_closePaperCrumpleOriginSet.setByUser() || !values.m_globalPaperCrumpleOriginSet.setByUser() ? values.m_closePaperCrumpleOrigin->value() : values.m_globalPaperCrumpleOrigin->value()));
    config.paper.close.forceDirection = detail::parse_force_direction((values.m_closePaperForceDirectionSet.setByUser() || !values.m_globalPaperForceDirectionSet.setByUser() ? values.m_closePaperForceDirection->value() : values.m_globalPaperForceDirection->value()));
    config.paper.close.rotationIntensity = detail::clamp_float((values.m_closePaperRotationIntensitySet.setByUser() || !values.m_globalPaperRotationIntensitySet.setByUser() ? values.m_closePaperRotationIntensity->value() : values.m_globalPaperRotationIntensity->value()), 0.0F, 1.0F);
    config.paper.close.settling = detail::clamp_float((!values.m_closePaperSettlingSet.setByUser() && !values.m_globalPaperSettlingSet.setByUser() && values.m_paperSettleDampingSet.setByUser() ? values.m_paperSettleDamping->value() : (values.m_closePaperSettlingSet.setByUser() || !values.m_globalPaperSettlingSet.setByUser() ? values.m_closePaperSettling->value() : values.m_globalPaperSettling->value())), 0.0F, 1.0F);
    config.paper.close.simulationQuality = detail::parse_simulation_quality((values.m_closePaperSimulationQualitySet.setByUser() || !values.m_globalPaperSimulationQualitySet.setByUser() ? values.m_closePaperSimulationQuality->value() : values.m_globalPaperSimulationQuality->value()));
    config.cloth.close.duration = detail::clamp_float((values.m_closeClothDurationSet.setByUser() || !values.m_globalClothDurationSet.setByUser() ? values.m_closeClothDuration->value() : values.m_globalClothDuration->value()), 0.0F);
    config.cloth.close.defaultAnimationEdge = detail::parse_default_animation_edge((values.m_closeClothDefaultAnimationEdgeSet.setByUser() || !values.m_globalClothDefaultAnimationEdgeSet.setByUser() ? values.m_closeClothDefaultAnimationEdge->value() : values.m_globalClothDefaultAnimationEdge->value()));
    config.cloth.close.side = detail::parse_side((values.m_closeClothSideSet.setByUser() || !values.m_globalClothSideSet.setByUser() ? values.m_closeClothSide->value() : values.m_globalClothSide->value()));
    config.cloth.close.edgeBounds = detail::parse_edge_bounds((values.m_closeClothEdgeBoundsSet.setByUser() || !values.m_globalClothEdgeBoundsSet.setByUser() ? values.m_closeClothEdgeBounds->value() : values.m_globalClothEdgeBounds->value()));
    config.cloth.close.flutter = detail::clamp_float((values.m_closeClothFlutterSet.setByUser() || !values.m_globalClothFlutterSet.setByUser() ? values.m_closeClothFlutter->value() : values.m_globalClothFlutter->value()), 0.0F, 1.0F);
    config.cloth.close.shading = detail::clamp_float((values.m_closeClothShadingSet.setByUser() || !values.m_globalClothShadingSet.setByUser() ? values.m_closeClothShading->value() : values.m_globalClothShading->value()), 0.0F, 1.0F);
    config.cloth.close.shine = detail::clamp_float((values.m_closeClothShineSet.setByUser() || !values.m_globalClothShineSet.setByUser() ? values.m_closeClothShine->value() : values.m_globalClothShine->value()), 0.0F, 1.0F);
    config.cloth.close.variation = detail::clamp_float((values.m_closeClothVariationSet.setByUser() || !values.m_globalClothVariationSet.setByUser() ? values.m_closeClothVariation->value() : values.m_globalClothVariation->value()), 0.0F, 1.0F);
    config.swarm.close.duration = (values.m_closeSwarmDurationSet.setByUser() || values.m_globalSwarmDurationSet.setByUser() ? detail::clamp_float((values.m_closeSwarmDurationSet.setByUser() || !values.m_globalSwarmDurationSet.setByUser() ? values.m_closeSwarmDuration->value() : values.m_globalSwarmDuration->value()), 0.0F) : -1.0);
    config.swarm.close.loneWindowSides = detail::parse_lone_window_sides((values.m_closeSwarmLoneWindowSidesSet.setByUser() || !values.m_globalSwarmLoneWindowSidesSet.setByUser() ? values.m_closeSwarmLoneWindowSides->value() : values.m_globalSwarmLoneWindowSides->value())).value_or(Flags<LoneWindowSides>{15});
    config.bubble.close.duration = detail::clamp_float((values.m_closeBubbleDurationSet.setByUser() || !values.m_globalBubbleDurationSet.setByUser() ? values.m_closeBubbleDuration->value() : values.m_globalBubbleDuration->value()), 0.0F);
    config.smoke.close.duration = detail::clamp_float((values.m_closeSmokeDurationSet.setByUser() || !values.m_globalSmokeDurationSet.setByUser() ? values.m_closeSmokeDuration->value() : values.m_globalSmokeDuration->value()), 0.0F);
    config.smoke.close.turbulence = detail::clamp_float((values.m_closeSmokeTurbulenceSet.setByUser() || !values.m_globalSmokeTurbulenceSet.setByUser() ? values.m_closeSmokeTurbulence->value() : values.m_globalSmokeTurbulence->value()), 0.0F, 1.0F);
    config.smoke.close.direction = detail::parse_direction((values.m_closeSmokeDirectionSet.setByUser() || !values.m_globalSmokeDirectionSet.setByUser() ? values.m_closeSmokeDirection->value() : values.m_globalSmokeDirection->value()));
    config.swarm.movement.sprite = (values.m_movementSwarmSpriteSet.setByUser() ? values.m_movementSwarmSprite->value() : values.m_swarmSprite->value());
    config.swarm.movement.count = detail::clamp_int((values.m_movementSwarmCountSet.setByUser() ? values.m_movementSwarmCount->value() : values.m_swarmCount->value()), 1, 400);
    config.swarm.movement.speed = detail::clamp_float((values.m_movementSwarmSpeedSet.setByUser() ? values.m_movementSwarmSpeed->value() : values.m_swarmSpeed->value()), 100.0F, 6000.0F);
    config.swarm.movement.stagger = detail::clamp_float((values.m_movementSwarmStaggerSet.setByUser() ? values.m_movementSwarmStagger->value() : values.m_swarmStagger->value()), 0.0F, 3.0F);
    config.swarm.movement.cohesion = detail::clamp_float((values.m_movementSwarmCohesionSet.setByUser() ? values.m_movementSwarmCohesion->value() : values.m_swarmCohesion->value()), 0.0F, 1.0F);
    config.swarm.movement.separation = detail::clamp_float((values.m_movementSwarmSeparationSet.setByUser() ? values.m_movementSwarmSeparation->value() : values.m_swarmSeparation->value()), 0.0F, 1.0F);
    config.swarm.movement.agility = detail::clamp_float((values.m_movementSwarmAgilitySet.setByUser() ? values.m_movementSwarmAgility->value() : values.m_swarmAgility->value()), 0.0F, 1.0F);
    config.swarm.movement.settling = detail::clamp_float((values.m_movementSwarmSettlingSet.setByUser() ? values.m_movementSwarmSettling->value() : values.m_swarmSettling->value()), 0.0F, 1.0F);
    config.swarm.movement.wander = detail::clamp_float((values.m_movementSwarmWanderSet.setByUser() ? values.m_movementSwarmWander->value() : values.m_swarmWander->value()), 0.0F, 1.0F);
    config.swarm.movement.variation = detail::clamp_float((values.m_movementSwarmVariationSet.setByUser() ? values.m_movementSwarmVariation->value() : values.m_swarmVariation->value()), 0.0F, 1.0F);
    config.swarm.open.sprite = (values.m_openSwarmSpriteSet.setByUser() ? values.m_openSwarmSprite->value() : values.m_swarmSprite->value());
    config.swarm.open.count = detail::clamp_int((values.m_openSwarmCountSet.setByUser() ? values.m_openSwarmCount->value() : values.m_swarmCount->value()), 1, 400);
    config.swarm.open.speed = detail::clamp_float((values.m_openSwarmSpeedSet.setByUser() ? values.m_openSwarmSpeed->value() : values.m_swarmSpeed->value()), 100.0F, 6000.0F);
    config.swarm.open.stagger = detail::clamp_float((values.m_openSwarmStaggerSet.setByUser() ? values.m_openSwarmStagger->value() : values.m_swarmStagger->value()), 0.0F, 3.0F);
    config.swarm.open.cohesion = detail::clamp_float((values.m_openSwarmCohesionSet.setByUser() ? values.m_openSwarmCohesion->value() : values.m_swarmCohesion->value()), 0.0F, 1.0F);
    config.swarm.open.separation = detail::clamp_float((values.m_openSwarmSeparationSet.setByUser() ? values.m_openSwarmSeparation->value() : values.m_swarmSeparation->value()), 0.0F, 1.0F);
    config.swarm.open.agility = detail::clamp_float((values.m_openSwarmAgilitySet.setByUser() ? values.m_openSwarmAgility->value() : values.m_swarmAgility->value()), 0.0F, 1.0F);
    config.swarm.open.settling = detail::clamp_float((values.m_openSwarmSettlingSet.setByUser() ? values.m_openSwarmSettling->value() : values.m_swarmSettling->value()), 0.0F, 1.0F);
    config.swarm.open.wander = detail::clamp_float((values.m_openSwarmWanderSet.setByUser() ? values.m_openSwarmWander->value() : values.m_swarmWander->value()), 0.0F, 1.0F);
    config.swarm.open.variation = detail::clamp_float((values.m_openSwarmVariationSet.setByUser() ? values.m_openSwarmVariation->value() : values.m_swarmVariation->value()), 0.0F, 1.0F);
    config.swarm.close.sprite = (values.m_closeSwarmSpriteSet.setByUser() ? values.m_closeSwarmSprite->value() : values.m_swarmSprite->value());
    config.swarm.close.count = detail::clamp_int((values.m_closeSwarmCountSet.setByUser() ? values.m_closeSwarmCount->value() : values.m_swarmCount->value()), 1, 400);
    config.swarm.close.speed = detail::clamp_float((values.m_closeSwarmSpeedSet.setByUser() ? values.m_closeSwarmSpeed->value() : values.m_swarmSpeed->value()), 100.0F, 6000.0F);
    config.swarm.close.stagger = detail::clamp_float((values.m_closeSwarmStaggerSet.setByUser() ? values.m_closeSwarmStagger->value() : values.m_swarmStagger->value()), 0.0F, 3.0F);
    config.swarm.close.cohesion = detail::clamp_float((values.m_closeSwarmCohesionSet.setByUser() ? values.m_closeSwarmCohesion->value() : values.m_swarmCohesion->value()), 0.0F, 1.0F);
    config.swarm.close.separation = detail::clamp_float((values.m_closeSwarmSeparationSet.setByUser() ? values.m_closeSwarmSeparation->value() : values.m_swarmSeparation->value()), 0.0F, 1.0F);
    config.swarm.close.agility = detail::clamp_float((values.m_closeSwarmAgilitySet.setByUser() ? values.m_closeSwarmAgility->value() : values.m_swarmAgility->value()), 0.0F, 1.0F);
    config.swarm.close.settling = detail::clamp_float((values.m_closeSwarmSettlingSet.setByUser() ? values.m_closeSwarmSettling->value() : values.m_swarmSettling->value()), 0.0F, 1.0F);
    config.swarm.close.wander = detail::clamp_float((values.m_closeSwarmWanderSet.setByUser() ? values.m_closeSwarmWander->value() : values.m_swarmWander->value()), 0.0F, 1.0F);
    config.swarm.close.variation = detail::clamp_float((values.m_closeSwarmVariationSet.setByUser() ? values.m_closeSwarmVariation->value() : values.m_swarmVariation->value()), 0.0F, 1.0F);
    return config;
}

} // namespace hyprimate::config

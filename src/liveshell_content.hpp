// Standalone imported wallpaper runtime. GPL-3.0.
#pragma once
#include "liveshell_source_shader.hpp"
#include "liveshell_web_audio.hpp"
#include "liveshell_web_properties.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>
namespace liveshell_canvas { class Canvas; }
namespace liveshell_layers { struct PreparedScene; }
namespace liveshell_web { class CanvasBackend; }
namespace liveshell_content {
inline constexpr int minManifestVersion = 1;
inline constexpr int qoiRasterManifestVersion = 69;
inline constexpr int namedEffectManifestVersion = 70;
inline constexpr int mixedParticleEmissionManifestVersion = 71;
inline constexpr int turbulenceManifestVersion = 72;
inline constexpr int ropeManifestVersion = 73;
inline constexpr int controlPointManifestVersion = 74;
inline constexpr int continuousParticleFollowManifestVersion = 75;
inline constexpr int particleLifetimeBiasManifestVersion = 76;
inline constexpr int steppedParticleAtlasManifestVersion = 77;
inline constexpr int particleSequenceSpeedManifestVersion = 78;
inline constexpr int expandedParticleSceneManifestVersion = 79;
inline constexpr int effectVisibilityScriptManifestVersion = 80;
inline constexpr int effectVisibilityUserManifestVersion = 81;
inline constexpr int orderedParticleForceManifestVersion = 82;
inline constexpr int signedParticleRopeManifestVersion = 83;
inline constexpr int vertexSkewManifestVersion = 84;
inline constexpr int sceneShaderAudioManifestVersion = 85;
inline constexpr int denseSceneManifestVersion = 86;
inline constexpr int translucentParticleGainManifestVersion = 87;
inline constexpr int particleCircleSequenceManifestVersion = 88;
inline constexpr int particleVortexManifestVersion = 89;
inline constexpr int particleTrailHistoryManifestVersion = 90;
inline constexpr int expandedSourceShaderProgramsManifestVersion = 91;
inline constexpr int expandedSceneLayersManifestVersion = 92;
inline constexpr int denseSpriteEmissionManifestVersion = 93;
inline constexpr int particleEmissionWindowManifestVersion = 94;
inline constexpr int expandedParticleRefractionManifestVersion = 95;
inline constexpr int webUnicodeFontManifestVersion = 96;
inline constexpr int childParticleTrailManifestVersion = 97;
inline constexpr int particleCombinedAlphaManifestVersion = 98;
inline constexpr int mixedSceneCaptureManifestVersion = 99;
inline constexpr int expandedLayerEffectsManifestVersion = 100;
inline constexpr int particleChildrenOnlyManifestVersion = 101;
inline constexpr int aggregateParticleSceneManifestVersion = 102;
inline constexpr int sceneScriptParallaxManifestVersion = 103;
inline constexpr int webStylesheetUrlManifestVersion = 104;
inline constexpr int fullHdWebManifestVersion = 105;
inline constexpr int binaryWebResourcesManifestVersion = 106;
inline constexpr int textureWebResourcesManifestVersion = 107;
inline constexpr int preciseBlurPreserveAlphaManifestVersion = 108;
inline constexpr int waterwavesPerspectiveAmountManifestVersion = 109;
inline constexpr int textEffectsManifestVersion = 110;
inline constexpr int unicodeSceneTextManifestVersion = 111;
inline constexpr int sceneArtworkManifestVersion = 112;
inline constexpr int particleCircleControlPointManifestVersion = 113;
inline constexpr int expandedParticleEmittersManifestVersion = 114;
inline constexpr int expandedParticleMotionManifestVersion = 115;
inline constexpr int rasterShaderCaptureManifestVersion = 116;
inline constexpr int projectedShaderCaptureManifestVersion = 117;
inline constexpr int expandedShaderCaptureManifestVersion = 118;
inline constexpr int sceneTintBindingsManifestVersion = 119;
inline constexpr int solidSceneSourceManifestVersion = 120;
inline constexpr int sceneBlurVisibilityManifestVersion = 121;
inline constexpr int particleWorldSpaceManifestVersion = 122;
inline constexpr int particlePerspectiveManifestVersion = 123;
inline constexpr int denseParticleTrailsManifestVersion = 124;
inline constexpr int textLineLimitsManifestVersion = 125;
inline constexpr int largerSourceShaderTableManifestVersion = 126;
inline constexpr int particleDepthOscillationManifestVersion = 127;
inline constexpr int projectedParticleForcesManifestVersion = 128;
inline constexpr int projectedParticleParentManifestVersion = 129;
inline constexpr int textAnchorManifestVersion = 130;
inline constexpr int fullscreenCompositionManifestVersion = 131;
inline constexpr int sceneStockVisibilityManifestVersion = 132;
inline constexpr int maskedFoliageManifestVersion = 133;
inline constexpr int longParticleTrailManifestVersion = 134;
inline constexpr int captureOnlyParticleRefractionManifestVersion = 135;
inline constexpr int sceneSourceVisibilityManifestVersion = 136;
inline constexpr int sceneShakeTimelineManifestVersion = 137;
inline constexpr int largerParticleRootCountManifestVersion = 138;
inline constexpr int projectedStaticParticleChildrenManifestVersion = 139;
inline constexpr int fullParticleSheetManifestVersion = 140;
inline constexpr int expandedParticleSceneBudgetsManifestVersion = 141;
inline constexpr int expandedSourceShaderSlotsManifestVersion = 142;
inline constexpr int sourceShaderInverseMvpManifestVersion = 143;
inline constexpr int expandedParticleRangeManifestVersion = 144;
inline constexpr int legacyParticleMaterialManifestVersion = 145;
inline constexpr int sourceShaderLayerInputAManifestVersion = 146;
inline constexpr int expandedAnalyticalSpritesManifestVersion = 147;
inline constexpr int expandedParticleFollowManifestVersion = 148;
inline constexpr int stockParticleRasterControlsManifestVersion = 149;
inline constexpr int sceneParticleAppearanceManifestVersion = 150;
inline constexpr int sceneParticleTimingManifestVersion = 151;
inline constexpr int sceneParticleRateCeilingManifestVersion = 152;
inline constexpr int sceneVideoTextureManifestVersion = 153;
inline constexpr int sourceShaderLocalPixelGeometryManifestVersion = 154;
inline constexpr int processedRasterCaptureManifestVersion = 155;
inline constexpr int processedCopyCaptureManifestVersion = 156;
inline constexpr int viewportCaptureManifestVersion = 157;
inline constexpr int skewCopyBackgroundManifestVersion = 158;
inline constexpr int cameraZoomManifestVersion = 159;
inline constexpr int independentVariableAnalyticalSpritesManifestVersion = 160;
inline constexpr int puppetWaterRippleManifestVersion = 161;
inline constexpr int textCopyBackgroundManifestVersion = 162;
inline constexpr int cameraShakeManifestVersion = 163;
inline constexpr int largeParticleVortexManifestVersion = 164;
inline constexpr int particleTiltManifestVersion = 165;
inline constexpr int spacedTurbulenceManifestVersion = 166;
inline constexpr int puppetLocalShaderManifestVersion = 167;
inline constexpr int timedSpacedTurbulenceManifestVersion = 168;
inline constexpr int wideTrailRateManifestVersion = 169;
inline constexpr int exactTrailRateManifestVersion = 170;
inline constexpr int expandedVariableTrailPoolManifestVersion = 171;
inline constexpr int expandedAnalyticalTrailsManifestVersion = 172;
inline constexpr int particleAudioManifestVersion = 173;
inline constexpr int composedParticleTiltManifestVersion = 174;
inline constexpr int independentSpawnLifetimeManifestVersion = 175;
inline constexpr int particleObjectProjectionManifestVersion = 176;
inline constexpr int worldSpaceSpawnManifestVersion = 177;
inline constexpr int deathParticleEventManifestVersion = 178;
inline constexpr int animatedShaderSamplerManifestVersion = 179;
inline constexpr int videoShaderSamplerManifestVersion = 180;
inline constexpr int maxManifestVersion = videoShaderSamplerManifestVersion;
inline constexpr int defaultWebFrameRate = 30;
struct SceneMediaProperties {
	std::string title, artist, contentType, albumTitle, subTitle, albumArtist, genres;
};
enum class SceneMediaPlayback { Stopped, Playing, Paused };
struct SceneMediaTimeline { double position = 0, duration = 0; };
struct SceneMediaThumbnail {
	bool hasThumbnail = false;
	std::array<double,3> primaryColor{}, secondaryColor{}, tertiaryColor{};
	std::array<double,3> textColor{1,1,1}, highContrastColor{1,1,1};
	// A provider can distinguish artwork changes that retain the same palette.
	std::uint64_t artworkRevision = 0;
};
struct SceneMediaUpdate {
	std::optional<bool> enabled;
	std::optional<SceneMediaProperties> properties;
	std::optional<SceneMediaPlayback> playback;
	std::optional<SceneMediaTimeline> timeline;
	std::optional<SceneMediaThumbnail> thumbnail;
};
using SceneUserPropertyValue = std::variant<bool,std::string,double,std::array<double,3>>;

class Engine {
public:
	Engine();
	~Engine();
	Engine(const Engine&) = delete;
	Engine& operator=(const Engine&) = delete;
	// An explicit storage path lets the host persist the selected wallpaper's local storage.
	bool load(const std::string& path, std::string& error, const std::string& storagePath = {});
	// The authority reads GPU-only Web metadata without running its scripts.
	bool loadSelected(const std::string& path, std::string& error);
	// Borrowed backend must outlive this web engine and share its owning thread.
	bool loadWeb(const std::string& path, liveshell_web::CanvasBackend& backend, std::string& error,
	             int width = 320, int height = 180, int fps = defaultWebFrameRate,
	             const std::string& initialStorage = {});
	// Last accepted localStorage state for rebuilding the same Web source.
	const std::string& webStorageSnapshot() const;
	// Playback transitions apply at the last active time. Frame times exclude pauses.
	bool setWebPlayback(bool paused, int fps, std::string& error);
	// Queue normalized top-left mouse coordinates for the next active Web frame.
	bool setWebPointer(double x, double y);
	// Queue the latest normalized stereo spectrum for the next active Web frame.
	bool setWebAudioSpectrum(const liveshell_web_audio::Spectrum& spectrum);
	// Submit interleaved normalized mono or stereo PCM on the owning thread.
	bool pushAudioPcm(const float* samples,std::size_t frames,unsigned sampleRate,unsigned channels);
	void stopAudioPcm() noexcept;
	// Queue a validated property delta on the owning thread for the next active tick.
	bool setWebUserProperties(const liveshell_web_properties::Batch& updates,std::string& error);
	bool renderWeb(uint8_t* rgba, std::size_t capacity, double seconds, std::string& error);
	bool webFrameBudgetExceeded() const;
	bool webHighResolution() const;
	int webGpuWidth() const;
	bool webRequiresGPU() const;
	// Future GPU consumers: retain stored scene rasters without CPU rendering.
	bool loadSceneData(const std::string& path, std::string& error, const SceneMediaThumbnail* initialThumbnail = nullptr);
	// Load rasters, shader graphs, and texture streams without evaluating the scene.
	bool loadSceneAssets(const std::string& path, std::string& error);
	// Advance slot-local media using the authoritative scene clock. Returned
	// indices identify exactly the canvases that need a new GPU texture upload.
	bool updateSceneTextures(double seconds,std::vector<std::size_t>& changed,std::string& error);
	bool prepareScene(liveshell_layers::PreparedScene& result, int outputWidth, int outputHeight, double seconds, std::string& error);
	// Evaluate once, then consume current state at the same time without reticking.
	bool evaluateScene(double seconds, std::string& error);
	// Normalized top-left input. Parallax uses the latest target; particle traces
	// record it at the next scene evaluation at or beyond the recording frontier.
	bool setScenePointer(double x, double y);
	// Set normalized top-left shader pointer coordinates and button state.
	bool setSceneShaderPointer(double x, double y, bool pressed);
	bool setSceneAudioSpectrum(const liveshell_web_audio::Spectrum& spectrum);
	// Deliver scene media data supplied by the host on the owning thread.
	bool setSceneMedia(const SceneMediaUpdate& update, std::string& error);
	// Replace current RGBA artwork, moving the old artwork to previous. Null clears both.
	bool setSceneArtwork(std::optional<liveshell_scene_artwork::Image> image,std::string& error);
	// Deliver boolean, combo, slider and RGB settings on the scene authority's owning thread.
	bool setSceneUserProperties(const std::vector<std::pair<std::string,SceneUserPropertyValue>>& updates,
	                            std::string& error);
	bool prepareCurrentScene(liveshell_layers::PreparedScene& result, int outputWidth, int outputHeight, double seconds, std::string& error);
	bool renderCurrentScene(uint8_t* rgba, double seconds, std::string& error);
	// Borrowed scene canvases, valid until successful load/clear/destruction.
	// updateSceneTextures advances the pixels in video-backed canvases.
	// Scene-data mode exposes no Canvas script globals. Use on the owning thread only.
	const std::vector<const liveshell_canvas::Canvas*>& sceneAssets() const;
	// Borrowed immutable shader programs for any scene load mode.
	const std::vector<liveshell_source_shader::Program>& scenePrograms() const;
	const std::vector<liveshell_source_shader::Graph>& sceneShaderGraphs() const;
	// Stable indexed asset count for normal proxy, data, or asset-only scenes.
	std::size_t sceneAssetCount() const;
	void clear();
	bool render(uint8_t* rgba, double seconds, std::string& error);
	const std::string& title() const;
	const std::string& type() const;
	const std::string& diagnostics() const;
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
} // namespace liveshell_content

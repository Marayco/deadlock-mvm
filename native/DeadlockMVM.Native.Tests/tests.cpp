#include "campath_math.hpp"
#include "camera_startup_policy.hpp"
#include "custom_fog_policy.hpp"
#include "d3d11_context_hook_policy.hpp"
#include "engine_movie_audio.hpp"
#include "free_camera_input.hpp"
#include "hook_lifecycle.hpp"
#include "tower_fade_value_owner.hpp"
#include "manual_camera_input_policy.hpp"
#include "manual_camera_math.hpp"
#include "manual_mouse_fallback.hpp"
#include "menu_pointer_feed_policy.hpp"
#include "movie_capture_queue_policy.hpp"
#include "movie_frame_resize_policy.hpp"
#include "movie_recording_progress.hpp"
#include "npc_healthbar_policy.hpp"
#include "npc_healthbar_hook.hpp"
#include "playback_speed_policy.hpp"
#include "tower_fade_override.hpp"
#include "tower_outline_hook.hpp"
#include "tower_outline_policy.hpp"
#include "optimistic_edit.hpp"
#include "pattern_scan.hpp"
#include "pipe_accept_policy.hpp"
#include "protocol.hpp"
#include "recording_visual_policy.hpp"
#include "replay_session_transition.hpp"
#include "replay_launch_policy.hpp"
#include "replay_timeline_policy.hpp"
#include "render_camera_policy.hpp"
#include "smvm_action_queue.hpp"
#include "smvm_input_gate.hpp"
#include "smvm_input_route.hpp"
#include "smvm_theme.hpp"
#include "world_depth_capture.hpp"

#include <imgui.h>
#include <libgmavi.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

struct FakeVtableMemory final {
    std::uint32_t protect_calls{};
    std::uint32_t fail_mask{};
    DWORD protection{PAGE_READONLY};
};

FakeVtableMemory fake_vtable_memory{};

bool FakeVtableProtect(
    void*,
    std::size_t,
    const DWORD protection,
    DWORD& prior) noexcept {
    prior = fake_vtable_memory.protection;
    ++fake_vtable_memory.protect_calls;
    if ((fake_vtable_memory.fail_mask &
         (1u << fake_vtable_memory.protect_calls)) != 0)
        return false;
    fake_vtable_memory.protection = protection;
    return true;
}

void* FakeVtableExchange(
    void* volatile* const address,
    void* const replacement,
    void* const expected) noexcept {
    const auto observed = *address;
    if (observed == expected)
        *address = replacement;
    return observed;
}

void FakeVtableFlush() noexcept {}

constexpr deadlock_mvm::VtableHookMemoryOps fake_vtable_ops{
    &FakeVtableProtect,
    &FakeVtableExchange,
    &FakeVtableFlush,
};

void Check(const bool condition, const std::string_view message) {
    if (condition)
        return;
    ++failures;
    std::cerr << "FAIL: " << message << '\n';
}

void PatternTests() {
    const auto pattern = deadlock_mvm::ParsePattern("48 8D ?? 01");
    Check(pattern.has_value(), "valid pattern parses");
    Check(!deadlock_mvm::ParsePattern("48 XYZ").has_value(), "invalid token is rejected");
    Check(!deadlock_mvm::ParsePattern("").has_value(), "empty pattern is rejected");
    if (!pattern)
        return;

    constexpr std::array<std::uint8_t, 12> bytes{
        0x00, 0x48, 0x8D, 0x10, 0x01, 0xFF,
        0x48, 0x8D, 0x99, 0x01, 0x00, 0x00,
    };
    const auto hits = deadlock_mvm::FindPattern(bytes.data(), bytes.size(), *pattern);
    Check(hits.size() == 2 && hits[0] == 1 && hits[1] == 6, "wildcard scan finds both exact offsets");
    Check(deadlock_mvm::FindPattern(bytes.data(), bytes.size(), *pattern, 1).size() == 1,
          "scan honors result cap");

    std::array<std::uint8_t, 16> instruction{};
    instruction[3] = 5;
    const auto address = reinterpret_cast<std::uintptr_t>(instruction.data());
    const auto target = deadlock_mvm::ResolveRipRelative(address, 3, 7);
    Check(target.has_value() && *target == address + 12, "RIP-relative displacement resolves");
}

void ProtocolTests() {
    using deadlock_mvm::DeadlockUiMode;
    using deadlock_mvm::SmvmActionType;
    using deadlock_mvm::ClampReplayTimelineTick;
    using deadlock_mvm::ComputeReplayTimelineGeometry;
    using deadlock_mvm::DesiredReplayPauseActionIndex;
    using deadlock_mvm::PlaybackSpeedFromPercent;
    using deadlock_mvm::IsCinematicStartPromptReady;
    using deadlock_mvm::IsReplayUiActionSessionCurrent;
    using deadlock_mvm::ReplayTimelineEditorOwnsKeyboard;
    using deadlock_mvm::ReplayTimelineTextInputConsumesKey;
    using deadlock_mvm::ShouldDrawCampathPlacementGuides;
    Check(deadlock_mvm::kProtocolVersion == 26,
          "native wire protocol version matches the movie-recording contract");
    Check(
        !deadlock_mvm::IsRepeatedMovieCameraSequence(0, 0) &&
        !deadlock_mvm::IsRepeatedMovieCameraSequence(0, 101) &&
        deadlock_mvm::IsRepeatedMovieCameraSequence(101, 101) &&
        !deadlock_mvm::IsRepeatedMovieCameraSequence(101, 102),
        "movie cadence policy recognizes duplicate Presents for cadence observation");
    Check(
        deadlock_mvm::EditorPlacementModifiersMatch(0, 4) &&
            deadlock_mvm::EditorPlacementModifiersMatch(1, 5) &&
            !deadlock_mvm::EditorPlacementModifiersMatch(1, 4),
        "modifier-free campath placement remains available while Shift is held");
    Check(
        deadlock_mvm::PlainReplayPauseModifiersMatch(0) &&
            deadlock_mvm::PlainReplayPauseModifiersMatch(4) &&
            !deadlock_mvm::PlainReplayPauseModifiersMatch(1) &&
            !deadlock_mvm::PlainReplayPauseModifiersMatch(2) &&
            !deadlock_mvm::PlainReplayPauseModifiersMatch(5) &&
            !deadlock_mvm::PlainReplayPauseModifiersMatch(8),
        "plain N replay pause remains available with Shift but no other modifier");
    Check(deadlock_mvm::ShouldCaptureMovieFrame(0, 0) &&
              deadlock_mvm::ShouldCaptureMovieFrame(721, 722) &&
              !deadlock_mvm::ShouldCaptureMovieFrame(722, 722) &&
              !deadlock_mvm::ShouldCaptureMovieFrame(723, 722),
          "Chroma capture stops exactly at the World frame contract");
    Check(deadlock_mvm::OutputFrameRate(300, 0.25) == 75 &&
              deadlock_mvm::OutputFrameRate(60, 1.0) == 60 &&
              deadlock_mvm::OutputFrameRate(600, 0.25) == 150 &&
              deadlock_mvm::OutputFrameRate(24, 0.25) == 6 &&
              deadlock_mvm::OutputFrameRate(300, 0.0) == 300 &&
              deadlock_mvm::OutputFrameRate(300, -1.0) == 300 &&
              deadlock_mvm::OutputFrameRate(300, std::numeric_limits<double>::quiet_NaN()) == 300 &&
              deadlock_mvm::OutputFrameRate(0, 0.25) == 1,
          "saved AVI declares the cinematic playback rate, not the sampling rate");
    Check(
        deadlock_mvm::IsGreenscreenFarPlaneDepth(0.0F, true) &&
            deadlock_mvm::IsGreenscreenFarPlaneDepth(
                deadlock_mvm::kGreenscreenFarDepthTolerance,
                true) &&
            !deadlock_mvm::IsGreenscreenFarPlaneDepth(0.001F, true) &&
            deadlock_mvm::IsGreenscreenFarPlaneDepth(1.0F, false) &&
            !deadlock_mvm::IsGreenscreenFarPlaneDepth(0.999F, false),
        "Green Screen far-plane tolerance preserves non-background scene depth");
    {
        // A failed Chroma plate must name the depth condition that rejected it
        // instead of only reporting that no key background was produced.
        constexpr std::size_t kGreenscreenWidth = 64;
        constexpr std::size_t kGreenscreenHeight = 32;
        const auto absent = deadlock_mvm::DiagnoseGreenscreenDepth(nullptr, 0, 0, true);
        Check(absent.reason == deadlock_mvm::GreenscreenDepthReason::depth_missing &&
                  deadlock_mvm::DescribeGreenscreenDepthReason(absent.reason) == "depth_missing",
              "no captured depth names the missing depth buffer");
        std::vector<float> depth(kGreenscreenWidth * kGreenscreenHeight, 0.375F);
        const auto near_only = deadlock_mvm::DiagnoseGreenscreenDepth(
            depth.data(), kGreenscreenWidth, kGreenscreenHeight, true);
        Check(near_only.reason == deadlock_mvm::GreenscreenDepthReason::no_far_plane_samples &&
                  near_only.samples == kGreenscreenWidth * kGreenscreenHeight &&
                  near_only.minimum == 0.375F && near_only.maximum == 0.375F &&
                  near_only.far_depth_is_zero,
              "depth with nothing at the chosen far plane names the far-plane miss and its range");
        std::fill(depth.begin(), depth.end(), 1.0F);
        const auto inverted = deadlock_mvm::DiagnoseGreenscreenDepth(
            depth.data(), kGreenscreenWidth, kGreenscreenHeight, false);
        Check(inverted.reason == deadlock_mvm::GreenscreenDepthReason::whole_frame_is_far &&
                  inverted.minimum == 1.0F && inverted.maximum == 1.0F,
              "an inverted far-plane polarity is reported as keying the whole frame");
        std::fill(depth.begin(), depth.begin() + kGreenscreenWidth, 0.0F);
        const auto mixed = deadlock_mvm::DiagnoseGreenscreenDepth(
            depth.data(), kGreenscreenWidth, kGreenscreenHeight, true);
        Check(mixed.reason == deadlock_mvm::GreenscreenDepthReason::far_plane_present &&
                  mixed.minimum == 0.0F && mixed.maximum == 1.0F,
              "a real far-plane region reports the observed depth range");
        std::fill(depth.begin(), depth.end(), std::numeric_limits<float>::quiet_NaN());
        const auto non_finite = deadlock_mvm::DiagnoseGreenscreenDepth(
            depth.data(), kGreenscreenWidth, kGreenscreenHeight, true);
        Check(non_finite.reason == deadlock_mvm::GreenscreenDepthReason::depth_missing &&
                  non_finite.samples == 0,
              "non-finite depth samples are not counted as usable depth");
        Check(deadlock_mvm::DescribeGreenscreenDepthReason(
                  deadlock_mvm::GreenscreenDepthReason::not_observed) == "not_observed",
              "a Chroma pass that never failed reports no rejection reason");
    }
    Check(deadlock_mvm::MovieCaptureQueueWaitExceededBudget(
              deadlock_mvm::kMovieCaptureQueueWaitBudgetMilliseconds) &&
              !deadlock_mvm::MovieCaptureQueueWaitExceededBudget(1400) &&
              deadlock_mvm::kMovieCaptureQueueWaitBudgetMilliseconds > 1400,
          "capture wait budget bounds a stalled writer above the slowest observed frame write");
    constexpr auto kTimingOffset = 14695981039346656037ULL;
    const auto timing_a = deadlock_mvm::AppendReplayTimingDigest(
        deadlock_mvm::AppendReplayTimingDigest(kTimingOffset, 1645), 1646);
    const auto timing_b = deadlock_mvm::AppendReplayTimingDigest(
        deadlock_mvm::AppendReplayTimingDigest(kTimingOffset, 1645), 1646);
    const auto timing_out_of_order = deadlock_mvm::AppendReplayTimingDigest(
        deadlock_mvm::AppendReplayTimingDigest(kTimingOffset, 1646), 1645);
    Check(timing_a == timing_b && timing_a != timing_out_of_order,
          "replay timing digest is deterministic and order-sensitive");
    constexpr deadlock_mvm::CameraSample camera_a{1, 2, 3, 4, 5, 6, 70};
    constexpr deadlock_mvm::CameraSample camera_b{1, 2, 3, 4, 5, 6, 71};
    const auto camera_digest_a = deadlock_mvm::AppendRenderedCameraDigest(
        kTimingOffset, camera_a);
    const auto camera_digest_a_repeat = deadlock_mvm::AppendRenderedCameraDigest(
        kTimingOffset, camera_a);
    const auto camera_digest_b = deadlock_mvm::AppendRenderedCameraDigest(
        kTimingOffset, camera_b);
    Check(camera_digest_a == camera_digest_a_repeat && camera_digest_a != camera_digest_b,
          "rendered camera digest covers position, angles, roll, and FOV deterministically");
    constexpr auto all_pass_bytes = deadlock_mvm::MovieCaptureFramePayloadBytes(
        1600, 900, true, true);
    Check(
        all_pass_bytes == 10'080'000u &&
            deadlock_mvm::MovieCaptureQueueFrameCapacity(all_pass_bytes) == 8u &&
            deadlock_mvm::MovieCaptureQueueFrameCapacity(
                deadlock_mvm::MovieCaptureFramePayloadBytes(3840, 2160, true, true)) == 1u &&
            deadlock_mvm::MovieCaptureQueueFrameCapacity(0) == 1u,
        "movie capture queue absorbs write bursts within a strict memory budget");
    Check(deadlock_mvm::MovieCaptureFramePayloadBytes(
              std::numeric_limits<std::uint32_t>::max(),
              std::numeric_limits<std::uint32_t>::max(), true, true) ==
              std::numeric_limits<std::size_t>::max(),
          "movie payload calculation saturates before multiplication can overflow");
    constexpr auto full_hd = deadlock_mvm::ResolveMovieOutputDimensions(
        deadlock_mvm::MovieOutputResolution::full_hd, 1600, 900);
    constexpr auto native_size = deadlock_mvm::ResolveMovieOutputDimensions(
        deadlock_mvm::MovieOutputResolution::game, 1600, 900);
    constexpr auto exact_fit = deadlock_mvm::FitMovieResizeRegion(1600, 900, 1920, 1080);
    constexpr auto pillar_fit = deadlock_mvm::FitMovieResizeRegion(1280, 1024, 1920, 1080);
    Check(full_hd.width == 1920 && full_hd.height == 1080 &&
              native_size.width == 1600 && native_size.height == 900 &&
              exact_fit.x == 0 && exact_fit.y == 0 &&
              exact_fit.width == 1920 && exact_fit.height == 1080 &&
              pillar_fit.width == 1350 && pillar_fit.height == 1080 &&
              pillar_fit.x == 285 &&
              deadlock_mvm::MovieNearestSourceCoordinate(1919, 1920, 1600) == 1599,
          "Full HD output preserves 16:9 and aspect-fits other game canvases deterministically");
    constexpr auto recording_progress =
        deadlock_mvm::ComputeMovieRecordingTickProgress(4028, 4861, 4653);
    Check(recording_progress.completed == 625 &&
              recording_progress.total == 833 &&
              recording_progress.remaining == 208,
          "recording progress reports completed, total, and remaining cinematic ticks");
    using deadlock_mvm::ShouldHideEditorUiDuringCinematic;
    using deadlock_mvm::ShouldOfferPlayCinematic;
    using deadlock_mvm::ShouldQueuePendingReplaySeek;
    using deadlock_mvm::ShouldSubmitReplayScrub;
    using deadlock_mvm::ClearPendingReplaySeekWhenDisabled;
    using deadlock_mvm::ClearReplayScrubWhenSeekActive;
    using deadlock_mvm::ClearReplayInputLeasesWhenSeekActive;
    using deadlock_mvm::ShouldLockCampathMiniMenuInput;
    using deadlock_mvm::ShouldLockReplayTimelineInput;
    using deadlock_mvm::ShouldStartCinematicForSpaceEvent;
    using deadlock_mvm::ShouldShowCampathPlacementList;
    using deadlock_mvm::ShouldShowEditorUi;
    using deadlock_mvm::ShouldShowReplayTimeline;

    Check(!deadlock_mvm::HasReachedCampathEnd(1499.51, 1500) &&
              deadlock_mvm::HasReachedCampathEnd(1500.0, 1500) &&
              !deadlock_mvm::HasReachedCampathEnd(
                  std::numeric_limits<double>::quiet_NaN(), 1500),
          "Campath completion follows the same fractional clock as camera evaluation");

    Check(deadlock_mvm::kReplayPresentationCommands ==
              std::array<std::string_view, 20>{
                  "sv_cheats 1",
                  "engine_frametime_warnings_enable 0",
                  "citadel_player_glow_disabled true",
                  "citadel_trooper_glow_disabled true",
                  "citadel_trooper_friendly_glow_disabled true",
                  "citadel_trooper_outline_enabled false",
                  "citadel_boss_glow_disabled true",
                  "citadel_unit_status_allies_see_thru_walls false",
                  "citadel_unit_status_enabled false",
                  "citadel_healthbars_enabled false",
                  "citadel_unit_status_max_total_bars 0",
                  "r_citadel_glow_health_bars false",
                  "citadel_hud_objective_health_enabled 0",
                  "r_citadel_see_thru_walls_opacity 0",
                  "citadel_unit_status_hide_names true",
                  "citadel_unit_status_old_hide_names true",
                  "citadel_camera_fade_viewed_near_opacity 1",
                  "r_citadel_clip_sphere_min_opacity 1",
                  "r_citadel_clip_sphere_distance_max 75",
                  "r_drawpanorama false"} &&
              deadlock_mvm::kDeadlockPresentationRestoreCommands ==
              std::array<std::string_view, 20>{
                  "citadel_player_glow_disabled false",
                  "citadel_trooper_glow_disabled false",
                  "citadel_trooper_friendly_glow_disabled true",
                  "citadel_trooper_outline_enabled false",
                  "citadel_boss_glow_disabled false",
                  "citadel_unit_status_allies_see_thru_walls true",
                  "citadel_unit_status_enabled true",
                  "citadel_healthbars_enabled true",
                  "citadel_unit_status_max_total_bars 6",
                  "r_citadel_glow_health_bars true",
                  "citadel_hud_objective_health_enabled 2",
                  "r_citadel_see_thru_walls_opacity 0.3",
                  "citadel_unit_status_hide_names false",
                  "citadel_unit_status_old_hide_names false",
                  "citadel_camera_fade_viewed_near_opacity 0.4",
                  "r_citadel_clip_sphere_min_opacity 0.4",
                  "r_citadel_clip_sphere_distance_max 75",
                  "engine_frametime_warnings_enable 1",
                  "r_drawpanorama true",
                  "sv_cheats 0"},
          "recording presentation has exact typed apply and emergency restore profiles");
    Check(!deadlock_mvm::ShouldSuppressTrooperHealthParticle(
              DeadlockUiMode::deadlock_ui, false) &&
              deadlock_mvm::ShouldSuppressTrooperHealthParticle(
                  DeadlockUiMode::smvm_replay_ui, false) &&
              deadlock_mvm::ShouldSuppressTrooperHealthParticle(
                  DeadlockUiMode::clean_footage, false) &&
              !deadlock_mvm::ShouldSuppressTrooperHealthParticle(
                  DeadlockUiMode::smvm_replay_ui, true),
          "trooper particle suppression is replay-presentation-only and fails open on shutdown");
    Check(!deadlock_mvm::ShouldSuppressTowerOutline(
              DeadlockUiMode::deadlock_ui, false) &&
              deadlock_mvm::ShouldSuppressTowerOutline(
                  DeadlockUiMode::smvm_replay_ui, false) &&
              deadlock_mvm::ShouldSuppressTowerOutline(
                  DeadlockUiMode::clean_footage, false) &&
              !deadlock_mvm::ShouldSuppressTowerOutline(
                  DeadlockUiMode::smvm_replay_ui, true),
          "tower outline suppression is replay-presentation-only and fails open on shutdown");
    const auto bootstrap_disconnect =
        deadlock_mvm::ResolveRecordingVisualHostDisconnectState({
            true,
            false,
            DeadlockUiMode::smvm_replay_ui,
        });
    Check(!bootstrap_disconnect.bootstrap_suppression_armed &&
              !bootstrap_disconnect.managed_snapshot_observed &&
              bootstrap_disconnect.local_mode == DeadlockUiMode::deadlock_ui,
          "host loss before the first managed snapshot retires bootstrap suppression and restores Deadlock presentation");
    Check(!deadlock_mvm::ShouldNotifyRecordingVisualHostDisconnectOnSnapshotAbsence(false) &&
              deadlock_mvm::ShouldNotifyRecordingVisualHostDisconnectOnSnapshotAbsence(true),
          "render-time snapshot absence becomes host loss only after a managed snapshot lease was observed");
    const auto observed_disconnect =
        deadlock_mvm::ResolveRecordingVisualHostDisconnectState({
            true,
            true,
            DeadlockUiMode::smvm_replay_ui,
        });
    Check(!observed_disconnect.bootstrap_suppression_armed &&
              observed_disconnect.managed_snapshot_observed &&
              observed_disconnect.local_mode == DeadlockUiMode::smvm_replay_ui,
          "host loss always retires bootstrap suppression while observed owners use normal recovery");
    Check(deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, false, 500, 0) &&
              !deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, true, 2000, 500) &&
              !deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, false, 1499, 500) &&
              deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, false, 1500, 500) &&
              !deadlock_mvm::ShouldAttemptRecordingVisualRestore(false, false, 1500, 500),
          "recording presentation restore debt retries at a bounded one-second cadence");
    Check(!deadlock_mvm::ShouldRequestManagedRecordingVisualRestore(true, true, true, false) &&
              deadlock_mvm::ShouldRequestManagedRecordingVisualRestore(true, false, true, false) &&
              !deadlock_mvm::ShouldRequestManagedRecordingVisualRestore(true, false, false, false) &&
              !deadlock_mvm::ShouldRequestManagedRecordingVisualRestore(true, false, true, true),
          "managed profile transactions cannot race the emergency inverse");
    Check(!deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, true, true, false, 1000, 0) &&
              deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, false, true, false, 1000, 0) &&
              deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  false, true, true, false, 1000, 0) &&
              deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  false, true, false, false, 1000, 0) &&
              !deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, false, false, false, 1000, 0) &&
              !deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, false, true, true, 1000, 0) &&
              !deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, false, true, false, 1499, 500) &&
              deadlock_mvm::ShouldQueueRecordingVisualRecoveryAction(
                  true, false, true, false, 1500, 500),
          "reconnect forward profile waits for the hard inverse and retry cadence");
    Check(deadlock_mvm::ShouldQueueInitialOwnerPresentationAction(false, true) &&
              deadlock_mvm::ShouldQueueInitialOwnerPresentationAction(true, false) &&
              !deadlock_mvm::ShouldQueueInitialOwnerPresentationAction(true, true),
          "owner forward intent waits behind hard native inverse debt");
    Check(deadlock_mvm::ResolveLocalRecordingPresentationMode(
              DeadlockUiMode::smvm_replay_ui,
              true, false, false, false, DeadlockUiMode::smvm_replay_ui,
              true, true, false) == DeadlockUiMode::deadlock_ui &&
              deadlock_mvm::ResolveLocalRecordingPresentationMode(
                  DeadlockUiMode::smvm_replay_ui,
                  false, true, false, false, DeadlockUiMode::smvm_replay_ui,
                  true, true, false) == DeadlockUiMode::deadlock_ui &&
              deadlock_mvm::ResolveLocalRecordingPresentationMode(
                  DeadlockUiMode::deadlock_ui,
                  false, false, false, true, DeadlockUiMode::smvm_replay_ui,
                  false, true, false) == DeadlockUiMode::deadlock_ui &&
              deadlock_mvm::ResolveLocalRecordingPresentationMode(
                  DeadlockUiMode::deadlock_ui,
                  false, false, false, true, DeadlockUiMode::smvm_replay_ui,
                  true, true, false) == DeadlockUiMode::smvm_replay_ui &&
              deadlock_mvm::ResolveLocalRecordingPresentationMode(
                  DeadlockUiMode::deadlock_ui,
                  false, false, false, true, DeadlockUiMode::clean_footage,
                  true, true, true) == DeadlockUiMode::deadlock_ui &&
              deadlock_mvm::ResolveLocalRecordingPresentationMode(
                  DeadlockUiMode::smvm_replay_ui,
                  false, false, false, false, DeadlockUiMode::deadlock_ui,
                  false, true, false) == DeadlockUiMode::smvm_replay_ui,
          "hard inverse and undelivered owner intent keep local rendering fail-closed");
    Check(deadlock_mvm::ResolveLocalRecordingPresentationMode(
              DeadlockUiMode::smvm_replay_ui,
              false, false, true, false, DeadlockUiMode::deadlock_ui,
              false, true, false) == DeadlockUiMode::deadlock_ui,
          "reconnect and replay-end recovery keep the local presentation fail-closed");
    using deadlock_mvm::ReplayEndRecordingVisualDisposition;
    Check(deadlock_mvm::ResolveReplayEndRecordingVisualDisposition(
              false, true, false, true, false) ==
                  ReplayEndRecordingVisualDisposition::wait_for_inverse &&
              deadlock_mvm::ResolveReplayEndRecordingVisualDisposition(
                  false, false, false, true, false) ==
                  ReplayEndRecordingVisualDisposition::wait_for_managed_restore &&
              deadlock_mvm::ResolveReplayEndRecordingVisualDisposition(
                  true, false, true, false, false) ==
                  ReplayEndRecordingVisualDisposition::retire_deadlock &&
              deadlock_mvm::ResolveReplayEndRecordingVisualDisposition(
                  true, false, false, true, false) ==
                  ReplayEndRecordingVisualDisposition::reassert_active &&
              deadlock_mvm::ResolveReplayEndRecordingVisualDisposition(
                  true, false, false, true, true) ==
                  ReplayEndRecordingVisualDisposition::wait_for_inverse,
          "terminal replay cleanup cannot leak its inverse into a newly active replay");
    Check(deadlock_mvm::MayQueueRecordingVisualActionWithoutActiveReplay(
              SmvmActionType::restore_deadlock_ui, -1) &&
              deadlock_mvm::MayQueueRecordingVisualActionWithoutActiveReplay(
                  SmvmActionType::set_deadlock_ui_mode,
                  static_cast<std::int32_t>(DeadlockUiMode::deadlock_ui)) &&
              !deadlock_mvm::MayQueueRecordingVisualActionWithoutActiveReplay(
                  SmvmActionType::set_deadlock_ui_mode,
                  static_cast<std::int32_t>(DeadlockUiMode::smvm_replay_ui)) &&
              !deadlock_mvm::MayQueueRecordingVisualActionWithoutActiveReplay(
                  SmvmActionType::play_from_start, -1),
          "inactive replay queue admits only typed presentation inverses");
    const auto managed_restore_proven =
        deadlock_mvm::ManagedSnapshotProvesRecordingVisualRestore(
            true, false, false, false);
    Check(managed_restore_proven &&
              !deadlock_mvm::ManagedSnapshotProvesRecordingVisualRestore(
                  true, false, false, true) &&
              !deadlock_mvm::ManagedSnapshotProvesRecordingVisualRestore(
                  true, true, false, false) &&
              !deadlock_mvm::ManagedSnapshotProvesRecordingVisualRestore(
                  false, false, false, false) &&
              deadlock_mvm::ShouldCancelRecordingVisualReassert(
                  true, managed_restore_proven) &&
              !deadlock_mvm::ShouldCancelRecordingVisualReassert(
                  true, false) &&
              deadlock_mvm::ShouldCancelRecordingVisualReassert(
                  false, false),
          "failed reconnect forward rollback retries while intentional Deadlock UI cancels");
    Check(deadlock_mvm::IsOwnerPresentationTransitionComplete(
              42, 42, true, false, true, false, false) &&
              deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  43, 43, true, true, false, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  42, 41, true, false, true, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  43, 42, true, false, true, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  0, 0, true, false, true, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  42, 42, false, false, true, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  42, 42, true, true, true, false, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  42, 42, true, false, true, true, false) &&
              !deadlock_mvm::IsOwnerPresentationTransitionComplete(
                  42, 42, true, false, true, false, true),
          "owner presentation intent needs a post-boundary generation acknowledgement and a stable managed target");
    Check(deadlock_mvm::RecordingVisualShutdownStep(false, 0) ==
                  deadlock_mvm::RecordingVisualShutdownAction::complete &&
              deadlock_mvm::RecordingVisualShutdownStep(true, 0) ==
                  deadlock_mvm::RecordingVisualShutdownAction::attempt_restore &&
              deadlock_mvm::RecordingVisualShutdownStep(true, 2) ==
                  deadlock_mvm::RecordingVisualShutdownAction::attempt_restore &&
              deadlock_mvm::RecordingVisualShutdownStep(true, 3) ==
                  deadlock_mvm::RecordingVisualShutdownAction::keep_module_resident,
          "shutdown retries restore debt three times and keeps the module resident on permanent failure");
    Check(deadlock_mvm::RecordingVisualShutdownStep(true, 3) ==
                  deadlock_mvm::RecordingVisualShutdownAction::keep_module_resident &&
              !deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, false, 3499, 3000) &&
              deadlock_mvm::ShouldAttemptRecordingVisualRestore(true, false, 4000, 3000) &&
              deadlock_mvm::RecordingVisualShutdownStep(false, 3) ==
                  deadlock_mvm::RecordingVisualShutdownAction::complete,
          "resident restore pump retries after the bounded shutdown batch and can later complete");
    Check(!deadlock_mvm::ShouldClearObservedRecordingVisualRestoreDebt(
                  true, true, false, false) &&
              !deadlock_mvm::ShouldClearObservedRecordingVisualRestoreDebt(
                  true, false, true, true) &&
              !deadlock_mvm::ShouldClearObservedRecordingVisualRestoreDebt(
                  true, false, false, true) &&
              deadlock_mvm::ShouldClearObservedRecordingVisualRestoreDebt(
                  false, true, true, true) &&
              deadlock_mvm::ShouldClearObservedRecordingVisualRestoreDebt(
                  false, true, false, false),
          "hard F9 and host-loss debt survives stale managed snapshots while soft debt yields to managed ownership");
    const auto zero_render_profile_observed =
        deadlock_mvm::ManagedSnapshotMayHaveRecordingVisualProfile(
            true, false, true, false);
    Check(zero_render_profile_observed &&
              deadlock_mvm::ShouldRestoreRecordingVisualProfileOnHostLoss(
                  zero_render_profile_observed, false, false, false) &&
              deadlock_mvm::ShouldRestoreRecordingVisualProfileOnHostLoss(
                  false, true, true, false) &&
              deadlock_mvm::ShouldRestoreRecordingVisualProfileOnHostLoss(
                  false, false, false, true),
          "pipe-observed recording profiles require host-loss restore even before the first render frame");
    Check(deadlock_mvm::IsExplicitRecordingVisualRecoveryAcknowledged(
              41, 41, true, false, false) &&
              !deadlock_mvm::IsExplicitRecordingVisualRecoveryAcknowledged(
                  41, 40, true, false, false) &&
              !deadlock_mvm::IsExplicitRecordingVisualRecoveryAcknowledged(
                  41, 41, true, true, false) &&
              !deadlock_mvm::IsExplicitRecordingVisualRecoveryAcknowledged(
                  41, 41, true, false, true) &&
              deadlock_mvm::IsRecordingVisualReassertAcknowledged(
                  42, 42, false, false) &&
              !deadlock_mvm::IsRecordingVisualReassertAcknowledged(
                  42, 42, true, false),
          "recording recovery generations require an exact stable managed acknowledgement");
    Check(deadlock_mvm::CanRetireRecordingVisualRestoreAttempt(
                  9, 9, false, false) &&
              deadlock_mvm::CanRetireRecordingVisualRestoreAttempt(
                  9, 9, true, true) &&
              !deadlock_mvm::CanRetireRecordingVisualRestoreAttempt(
                  9, 9, true, false) &&
              !deadlock_mvm::CanRetireRecordingVisualRestoreAttempt(
                  9, 10, false, false),
          "new requests and disconnected logical recovery survive an older inverse completion");

    Check(ClampReplayTimelineTick(-50, 1000) == 0 &&
              ClampReplayTimelineTick(500, 1000) == 500 &&
              ClampReplayTimelineTick(1500, 1000) == 1000,
          "typed timeline ticks clamp to the replay range");
    Check(DesiredReplayPauseActionIndex(false) == 1 &&
              DesiredReplayPauseActionIndex(true) == 0,
          "timeline pause button requests an explicit destination state");
    Check(!ShouldOfferPlayCinematic(0) && !ShouldOfferPlayCinematic(2) &&
              ShouldOfferPlayCinematic(3) && ShouldOfferPlayCinematic(128),
          "Play Cinematic becomes available at three cameras");
    Check(ShouldShowCampathPlacementList(true, 1) &&
              !ShouldShowCampathPlacementList(false, 1) &&
              !ShouldShowCampathPlacementList(true, 0),
          "left Campath mini menu appears only after a camera is placed");
    Check(ShouldDrawCampathPlacementGuides(true, false, true, false, true) &&
              !ShouldDrawCampathPlacementGuides(false, false, true, false, true) &&
              !ShouldDrawCampathPlacementGuides(true, true, true, false, true) &&
              !ShouldDrawCampathPlacementGuides(true, false, false, false, true) &&
              !ShouldDrawCampathPlacementGuides(true, false, true, true, true) &&
              !ShouldDrawCampathPlacementGuides(true, false, true, false, false),
          "world camera and path guides require Movie UI and hide for Clean Footage or playback");
    Check(ReplayTimelineEditorOwnsKeyboard(true, true, true) &&
              !ReplayTimelineEditorOwnsKeyboard(false, true, true) &&
              !ReplayTimelineEditorOwnsKeyboard(true, false, true) &&
              !ReplayTimelineEditorOwnsKeyboard(true, true, false),
          "timeline text input owns keyboard only in visible timeline interaction mode");
    Check(ReplayTimelineTextInputConsumesKey(true, false) &&
              !ReplayTimelineTextInputConsumesKey(true, true) &&
              !ReplayTimelineTextInputConsumesKey(false, false),
          "timeline text input never consumes the configured menu escape key");
    Check(!ShouldQueuePendingReplaySeek(true, true, -1, 100, 0) &&
              !ShouldQueuePendingReplaySeek(true, false, 0, 100, 0) &&
              !ShouldQueuePendingReplaySeek(true, true, 0, 99, 100) &&
              ShouldQueuePendingReplaySeek(true, true, 0, 100, 100),
          "the first typed seek waits for fresh replay readiness and retries without another click");
    Check(ShouldSubmitReplayScrub(true, true, false) &&
              !ShouldSubmitReplayScrub(true, true, true) &&
              !ShouldSubmitReplayScrub(false, true, false) &&
              !ShouldSubmitReplayScrub(true, false, false),
          "scrub deactivation never queues a stale target during an active seek");
    bool pending_seek = true;
    std::uint64_t pending_seek_retry = 123;
    std::uint64_t pending_seek_session = 18;
    ClearPendingReplaySeekWhenDisabled(
        false, pending_seek, pending_seek_retry, pending_seek_session);
    Check(!pending_seek && pending_seek_retry == 0 && pending_seek_session == 0,
          "an active protected seek clears an older typed-seek retry lease");
    bool replay_scrubbing = true;
    std::uint64_t scrub_session = 18;
    ClearReplayScrubWhenSeekActive(true, replay_scrubbing, scrub_session);
    Check(!replay_scrubbing && scrub_session == 0,
          "an active protected seek retires slider ownership so telemetry resumes");
    pending_seek = true;
    pending_seek_retry = 456;
    pending_seek_session = 19;
    replay_scrubbing = true;
    scrub_session = 19;
    ClearReplayInputLeasesWhenSeekActive(
        true,
        pending_seek,
        pending_seek_retry,
        pending_seek_session,
        replay_scrubbing,
        scrub_session);
    Check(!pending_seek && pending_seek_retry == 0 && pending_seek_session == 0 &&
              !replay_scrubbing && scrub_session == 0,
          "a protected seek clears typed and slider leases even while the timeline is hidden");
    Check(IsReplayUiActionSessionCurrent(true, 18, 18) &&
              !IsReplayUiActionSessionCurrent(true, 18, 17) &&
              !IsReplayUiActionSessionCurrent(false, 18, 18) &&
              !IsReplayUiActionSessionCurrent(true, 0, 0),
          "typed seek retries and timeline scrubs are fenced to their source replay session");
    Check(IsCinematicStartPromptReady(true, true, 3, 1002, 1000, 1000, true, false) &&
              !IsCinematicStartPromptReady(true, true, 2, 1000, 1000, 1000, true, false) &&
              !IsCinematicStartPromptReady(true, true, 3, 1003, 1000, 1000, true, false) &&
              !IsCinematicStartPromptReady(true, true, 3, 1000, 1001, 1000, true, false) &&
              !IsCinematicStartPromptReady(true, true, 3, 1000, 1000, 1000, false, false) &&
              !IsCinematicStartPromptReady(true, true, 3, 1000, 1000, 1000, true, true),
          "cinematic Space prompt appears only at the first camera after protected preparation");
    Check(PlaybackSpeedFromPercent(25.0) == 0.25 &&
              PlaybackSpeedFromPercent(100.0) == 1.0 &&
              PlaybackSpeedFromPercent(400.0) == 4.0 &&
              PlaybackSpeedFromPercent(-20.0) == 0.01 &&
              PlaybackSpeedFromPercent(5000.0) == 10.0,
          "custom replay speed converts percentages and clamps to the supported engine range");
    Check(ShouldStartCinematicForSpaceEvent(true, true, true, false, false) &&
              !ShouldStartCinematicForSpaceEvent(true, false, true, false, false) &&
              !ShouldStartCinematicForSpaceEvent(true, true, true, true, false) &&
              !ShouldStartCinematicForSpaceEvent(true, true, true, false, true) &&
              !ShouldStartCinematicForSpaceEvent(false, true, true, false, false),
          "cinematic start requires a fresh non-repeated Space press after the prompt appears");
    Check(ShouldShowReplayTimeline(true, true, true) &&
              !ShouldShowReplayTimeline(false, true, true) &&
              !ShouldShowReplayTimeline(true, false, true) &&
              !ShouldShowReplayTimeline(true, true, false),
          "mini timeline renders only for the active internal replay UI");
    Check(ShouldHideEditorUiDuringCinematic(true, true) &&
              !ShouldHideEditorUiDuringCinematic(false, true) &&
              !ShouldHideEditorUiDuringCinematic(true, false),
          "Hide UI removes editor surfaces only while the cinematic is rolling");
    Check(!ShouldShowEditorUi(true, true, false) &&
              ShouldShowEditorUi(true, true, true) &&
              ShouldShowEditorUi(true, false, false) &&
              ShouldShowEditorUi(false, false, true) &&
              !ShouldShowEditorUi(false, false, false),
          "opening the interaction menu visibly overrides cinematic and presentation hiding");
    Check(ShouldLockReplayTimelineInput(false, false) &&
              ShouldLockReplayTimelineInput(false, true) &&
              !ShouldLockReplayTimelineInput(true, true) &&
              !ShouldLockReplayTimelineInput(true, false),
          "timeline pointer input follows the menu while seek-sensitive controls lock individually");
    Check(ShouldLockCampathMiniMenuInput(false, false) &&
              ShouldLockCampathMiniMenuInput(false, true) &&
              ShouldLockCampathMiniMenuInput(true, true) &&
              !ShouldLockCampathMiniMenuInput(true, false),
          "campath mini-menu remains locked while a seek is in progress");
    constexpr auto bottom_timeline = ComputeReplayTimelineGeometry(1920.0F, 1080.0F, 1.0F, false);
    Check(bottom_timeline.x == 530.0F && bottom_timeline.y == 968.0F &&
              bottom_timeline.width == 860.0F && bottom_timeline.height == 96.0F,
          "mini timeline has a compact two-row centered bottom layout");
    constexpr auto narrow_timeline = ComputeReplayTimelineGeometry(320.0F, 200.0F, 1.0F, true);
    Check(narrow_timeline.x == 16.0F && narrow_timeline.y == 16.0F &&
              narrow_timeline.width == 288.0F && narrow_timeline.height == 96.0F,
          "mini timeline clamps inside narrow viewports");

    Check(deadlock_mvm::ShouldSuppressGameplayInput(true, false, false) &&
              !deadlock_mvm::ShouldSuppressGameplayInput(false, false, false) &&
              !deadlock_mvm::ShouldSuppressGameplayInput(true, true, false) &&
              !deadlock_mvm::ShouldSuppressGameplayInput(true, false, true),
          "camera takeover suppresses only otherwise-unhandled gameplay input");
    Check(deadlock_mvm::ShouldReserveEditorMenuBinding(true, true, true) &&
              !deadlock_mvm::ShouldReserveEditorMenuBinding(false, true, true) &&
              !deadlock_mvm::ShouldReserveEditorMenuBinding(true, false, true) &&
              !deadlock_mvm::ShouldReserveEditorMenuBinding(true, true, false),
          "the editor menu binding stays reserved for the active SMVM replay");

    int hook_target = 0;
    int original_target = 0;
    int foreign_target = 0;
    Check(deadlock_mvm::IsSafeHookSlotObservation(&hook_target, &hook_target, &original_target),
          "hook detach accepts removing the published hook");
    Check(deadlock_mvm::IsSafeHookSlotObservation(&original_target, &hook_target, &original_target),
          "hook detach accepts an already-restored original");
    Check(!deadlock_mvm::IsSafeHookSlotObservation(&foreign_target, &hook_target, &original_target),
          "hook detach rejects an unknown chained target");
    wchar_t executable_argument[] = L"project8.exe";
    wchar_t insecure_argument[] = L"-insecure";
    wchar_t replay_argument[] = L"+playdemo";
    wchar_t replay_path_argument[] = L"replays/example";
    wchar_t replay_lookalike_argument[] = L"+playdemoevil";
    wchar_t pause_argument[] = L"+demo_pause";
    wchar_t secure_argument[] = L"-secure";
    wchar_t* valid_replay_arguments[]{
        executable_argument, insecure_argument, replay_argument, replay_path_argument};
    wchar_t* missing_insecure_arguments[]{
        executable_argument, replay_argument, replay_path_argument};
    wchar_t* replay_lookalike_arguments[]{
        executable_argument, insecure_argument, replay_lookalike_argument, replay_path_argument};
    wchar_t* missing_replay_value_arguments[]{
        executable_argument, insecure_argument, replay_argument, pause_argument};
    wchar_t* conflicting_secure_arguments[]{
        executable_argument, insecure_argument, secure_argument,
        replay_argument, replay_path_argument};
    Check(deadlock_mvm::HasRequiredReplayLaunchArguments(4, valid_replay_arguments) &&
              !deadlock_mvm::HasRequiredReplayLaunchArguments(3, missing_insecure_arguments) &&
              !deadlock_mvm::HasRequiredReplayLaunchArguments(4, replay_lookalike_arguments) &&
              !deadlock_mvm::HasRequiredReplayLaunchArguments(4, missing_replay_value_arguments) &&
              !deadlock_mvm::HasRequiredReplayLaunchArguments(5, conflicting_secure_arguments),
          "native launch gate requires exact insecure/replay tokens without secure conflict");
    auto** const protected_slot = static_cast<void**>(VirtualAlloc(
        nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Check(protected_slot != nullptr, "vtable lifecycle test page allocates");
    if (protected_slot != nullptr) {
        *protected_slot = &original_target;
        DWORD writable_protection = 0;
        Check(VirtualProtect(
                  protected_slot, sizeof(void*), PAGE_READONLY, &writable_protection) != FALSE,
              "vtable lifecycle test page becomes read-only");
        deadlock_mvm::VtableHookSlotState slot_state{
            protected_slot, &original_target, &hook_target};
        Check(deadlock_mvm::PublishVtableHook(slot_state) &&
                  *protected_slot == &hook_target && slot_state.published,
              "vtable hook publishes and retains ownership");
        MEMORY_BASIC_INFORMATION published_memory{};
        Check(VirtualQuery(
                  protected_slot, &published_memory, sizeof(published_memory)) ==
                  sizeof(published_memory) &&
                  (published_memory.Protect & 0xFF) == PAGE_READONLY,
              "vtable hook publication restores page protection");
        Check(deadlock_mvm::RestoreVtableHook(slot_state) &&
                  *protected_slot == &original_target &&
                  !deadlock_mvm::NeedsVtableHookRecovery(slot_state),
              "vtable hook restore proves pointer and protection cleanup");

        DWORD readonly_protection = 0;
        Check(VirtualProtect(
                  protected_slot, sizeof(void*), PAGE_READWRITE, &readonly_protection) != FALSE,
              "vtable lifecycle creates simulated protection debt");
        slot_state.protection_debt = true;
        slot_state.original_protection = PAGE_READONLY;
        Check(deadlock_mvm::RestoreVtableHook(slot_state) &&
                  !deadlock_mvm::NeedsVtableHookRecovery(slot_state),
              "vtable lifecycle retires standalone page-protection debt");
        MEMORY_BASIC_INFORMATION recovered_memory{};
        Check(VirtualQuery(
                  protected_slot, &recovered_memory, sizeof(recovered_memory)) ==
                  sizeof(recovered_memory) &&
                  (recovered_memory.Protect & 0xFF) == PAGE_READONLY,
              "vtable lifecycle restores the retained original protection");
        static_cast<void>(VirtualFree(protected_slot, 0, MEM_RELEASE));
    }
    void* failed_protection_slot = &original_target;
    deadlock_mvm::VtableHookSlotState failed_protection_state{
        &failed_protection_slot, &original_target, &hook_target};
    fake_vtable_memory = {.fail_mask = 1u << 2};
    Check(!deadlock_mvm::PublishVtableHook(
              failed_protection_state, fake_vtable_ops) &&
              failed_protection_slot == &hook_target &&
              failed_protection_state.published &&
              failed_protection_state.protection_debt,
          "failed post-publish protection restore retains pointer and protection debt");
    fake_vtable_memory.fail_mask = 0;
    Check(deadlock_mvm::RestoreVtableHook(
              failed_protection_state, fake_vtable_ops) &&
              failed_protection_slot == &original_target &&
              fake_vtable_memory.protection == PAGE_READONLY &&
              !deadlock_mvm::NeedsVtableHookRecovery(failed_protection_state),
          "failed protection publication rolls back to the first prior protection");

    void* retained_hook_slot = &original_target;
    deadlock_mvm::VtableHookSlotState retained_hook_state{
        &retained_hook_slot, &original_target, &hook_target};
    fake_vtable_memory = {.fail_mask = (1u << 2) | (1u << 3)};
    Check(!deadlock_mvm::PublishVtableHook(retained_hook_state, fake_vtable_ops) &&
              !deadlock_mvm::RestoreVtableHook(retained_hook_state, fake_vtable_ops) &&
              deadlock_mvm::NeedsVtableHookRecovery(retained_hook_state),
          "failed rollback retains hook reachability and refuses cleanup");
    fake_vtable_memory.fail_mask = 0;
    Check(deadlock_mvm::RestoreVtableHook(retained_hook_state, fake_vtable_ops),
          "retained hook reachability can be retired by a later cleanup pass");

    void* foreign_slot = &foreign_target;
    deadlock_mvm::VtableHookSlotState foreign_slot_state{
        &foreign_slot, &original_target, &hook_target};
    fake_vtable_memory = {};
    Check(!deadlock_mvm::PublishVtableHook(foreign_slot_state, fake_vtable_ops) &&
              foreign_slot == &foreign_target &&
              !deadlock_mvm::NeedsVtableHookRecovery(foreign_slot_state),
          "foreign slot value is never replaced or misreported as reachable");
    float detached_tower_fade = 0.65F;
    float current_tower_fade = 0.35F;
    const deadlock_mvm::TowerFadeValueMemoryOps tower_fade_memory{
        [](float* value) noexcept { return value != nullptr; },
        [](float* value, std::uint32_t& bits) noexcept {
            bits = std::bit_cast<std::uint32_t>(*value);
            return true;
        },
        [](float* value, const std::uint32_t bits) noexcept {
            *value = std::bit_cast<float>(bits);
            return true;
        },
    };
    deadlock_mvm::TowerFadeValueOwner tower_fade_owner{};
    Check(deadlock_mvm::CaptureTowerFadeValue(
              tower_fade_owner, &detached_tower_fade, tower_fade_memory),
          "tower fade owner captures the exact live baseline before forcing");
    detached_tower_fade = 1.0F;
    Check(deadlock_mvm::RestoreTowerFadeValue(
              tower_fade_owner, &current_tower_fade, tower_fade_memory) &&
              detached_tower_fade == 1.0F && current_tower_fade == 0.35F &&
              !tower_fade_owner.original_captured,
          "tower fade owner retires detached writable storage without touching it");
    Check(deadlock_mvm::CaptureTowerFadeValue(
              tower_fade_owner, &current_tower_fade, tower_fade_memory),
          "tower fade owner captures replacement storage independently");
    current_tower_fade = 1.0F;
    Check(deadlock_mvm::RestoreTowerFadeValue(
              tower_fade_owner, &current_tower_fade, tower_fade_memory) &&
              current_tower_fade == 0.35F,
          "tower fade owner restores the exact baseline only through current storage");
    const deadlock_mvm::TowerFadeValueMemoryOps failing_tower_fade_read{
        [](float* value) noexcept { return value != nullptr; },
        [](float*, std::uint32_t&) noexcept { return false; },
        [](float*, std::uint32_t) noexcept { return true; },
    };
    deadlock_mvm::TowerFadeValueOwner failed_capture_owner{};
    Check(!deadlock_mvm::CaptureTowerFadeValue(
              failed_capture_owner, &current_tower_fade, failing_tower_fade_read) &&
              !failed_capture_owner.original_captured &&
              failed_capture_owner.active_value == nullptr,
          "failed tower fade reads never publish partial baseline ownership");
    Check(deadlock_mvm::CaptureTowerFadeValue(
              tower_fade_owner, &current_tower_fade, tower_fade_memory),
          "tower fade owner captures a baseline for failed-write recovery");
    current_tower_fade = 1.0F;
    const deadlock_mvm::TowerFadeValueMemoryOps failing_tower_fade_write{
        [](float* value) noexcept { return value != nullptr; },
        [](float* value, std::uint32_t& bits) noexcept {
            bits = std::bit_cast<std::uint32_t>(*value);
            return true;
        },
        [](float*, std::uint32_t) noexcept { return false; },
    };
    Check(!deadlock_mvm::RestoreTowerFadeValue(
              tower_fade_owner, &current_tower_fade, failing_tower_fade_write) &&
              tower_fade_owner.original_captured &&
              tower_fade_owner.active_value == &current_tower_fade &&
              current_tower_fade == 1.0F,
          "failed tower fade writes retain exact ownership for a later restore");
    Check(deadlock_mvm::RestoreTowerFadeValue(
              tower_fade_owner, &current_tower_fade, tower_fade_memory) &&
              current_tower_fade == 0.35F,
          "tower fade restoration succeeds after a transient write failure");

    deadlock_mvm::SmvmActionQueue action_queue;
    deadlock_mvm::SmvmActionPayload queued_action{};
    queued_action.type = deadlock_mvm::SmvmActionType::toggle_replay_pause;
    queued_action.replay_session_generation = 17;
    const auto first_generation = action_queue.Generation();
    Check(action_queue.TryPush(queued_action, first_generation), "editor action queues in its connection epoch");
    action_queue.Invalidate();
    deadlock_mvm::SmvmActionPayload popped_action{};
    Check(!action_queue.TryPop(popped_action), "editor action does not survive connection invalidation");
    Check(!action_queue.TryPush(queued_action, first_generation), "stale producer epoch is rejected");
    const auto second_generation = action_queue.Generation();
    queued_action.replay_session_generation = 18;
    Check(action_queue.TryPush(queued_action, second_generation) && action_queue.TryPop(popped_action) &&
              popped_action.type == deadlock_mvm::SmvmActionType::toggle_replay_pause &&
              popped_action.replay_session_generation == 18,
          "current connection epoch still transfers editor actions");

    deadlock_mvm::SmvmActionPayload slider_action{};
    slider_action.type = deadlock_mvm::SmvmActionType::set_custom_fog_value;
    slider_action.index = 0;
    slider_action.value = 100.0;
    slider_action.replay_session_generation = 18;
    Check(action_queue.TryPush(slider_action, second_generation),
          "first continuous slider value queues");
    slider_action.value = 250.0;
    Check(action_queue.TryPush(slider_action, second_generation) &&
              action_queue.TryPop(popped_action) && popped_action.value == 250.0,
          "adjacent continuous slider values coalesce to the newest value");
    slider_action.index = 1;
    slider_action.value = 500.0;
    Check(action_queue.TryPush(slider_action, second_generation),
          "a different slider remains a distinct action");
    queued_action.type = deadlock_mvm::SmvmActionType::reset_custom_fog;
    Check(action_queue.TryPush(queued_action, second_generation),
          "a reset action queues as an ordering barrier");
    slider_action.index = 1;
    slider_action.value = 750.0;
    Check(action_queue.TryPush(slider_action, second_generation),
          "continuous edits after a reset do not rewrite pre-reset values");
    Check(action_queue.TryPop(popped_action) && popped_action.value == 500.0 &&
              action_queue.TryPop(popped_action) &&
              popped_action.type == deadlock_mvm::SmvmActionType::reset_custom_fog &&
              action_queue.TryPop(popped_action) && popped_action.value == 750.0,
          "continuous edit ordering barriers are preserved");

    const auto ready_capture = deadlock_mvm::SmvmCaptureAvailability{
        true, true, true, true, true, true, true, true, false, false};
    Check(deadlock_mvm::CaptureRejectionFor(ready_capture) ==
              deadlock_mvm::SmvmCaptureRejection::none,
          "capture gate accepts one fresh Free Roam frame");
    auto rejected_capture = ready_capture;
    rejected_capture.replay_available = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::replay_unavailable,
          "capture gate reports replay loss precisely");
    rejected_capture = ready_capture;
    rejected_capture.free_roam = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::not_in_free_roam,
          "capture gate reports observer-mode loss precisely");
    rejected_capture = ready_capture;
    rejected_capture.manual_camera_requested = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::not_in_free_roam,
          "capture gate rejects Deadlock observer roam without an SMVM camera request");
    rejected_capture = ready_capture;
    rejected_capture.manual_camera_active = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::not_in_free_roam,
          "capture gate rejects an SMVM camera request before rendered ownership is active");
    rejected_capture = ready_capture;
    rejected_capture.snapshot_fresh = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::snapshot_stale,
          "capture gate distinguishes a stale editor snapshot");
    rejected_capture = ready_capture;
    rejected_capture.camera_readable = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::camera_unreadable,
          "capture gate distinguishes an unreadable camera");
    rejected_capture = ready_capture;
    rejected_capture.hook_frame_fresh = false;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::hook_frame_stale,
          "capture gate distinguishes a stale hook frame");
    rejected_capture = ready_capture;
    rejected_capture.campath_owns_camera = true;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::campath_owns_camera,
          "capture gate reports Campath ownership precisely");
    rejected_capture = ready_capture;
    rejected_capture.capture_pending = true;
    Check(deadlock_mvm::CaptureRejectionFor(rejected_capture) ==
              deadlock_mvm::SmvmCaptureRejection::capture_already_pending,
          "capture gate rejects a duplicate pending request");

    deadlock_mvm::SmvmInputRoute mouse_route;
    Check(mouse_route.Claim(1u), "first raw mouse route owns the physical press");
    Check(!mouse_route.Claim(2u), "legacy duplicate does not create a second mouse press");
    Check(mouse_route.Release(1u), "raw mouse release is consumed by its owning route");
    Check(mouse_route.HasAny(), "legacy route remains owned until its matching release");
    Check(mouse_route.Release(2u) && !mouse_route.HasAny(),
          "both delivery routes drain without a stuck mouse button");

    constexpr std::array<std::uint8_t, 4> enable_input_code{0x88, 0x51, 0x48, 0xC3};
    std::uint8_t input_state_offset = 0;
    Check(deadlock_mvm::TryDecodeInputEnabledStateOffset(
              enable_input_code.data(), enable_input_code.size(), input_state_offset) &&
              input_state_offset == 0x48,
          "typed input gate decodes the validated InputSystem enable-state offset");
    auto invalid_enable_input_code = enable_input_code;
    invalid_enable_input_code[3] = 0x90;
    Check(!deadlock_mvm::TryDecodeInputEnabledStateOffset(
              invalid_enable_input_code.data(), invalid_enable_input_code.size(),
              input_state_offset),
          "input gate fails closed when the EnableInput implementation changes");

    float optimistic_value = 70.0F;
    double optimistic_since = -1.0;
    deadlock_mvm::MarkOptimisticEdit(
        90.0F, 10.0F, 170.0F, 1.0, optimistic_value, optimistic_since);
    Check(optimistic_value == 90.0F && optimistic_since == 1.0,
          "slider edit publishes one clamped optimistic value");
    const auto waiting_edit = deadlock_mvm::ReconcileOptimisticEdit(
        70.0F, 1.05, 2.0, 0.001F, optimistic_value, optimistic_since);
    Check(waiting_edit == deadlock_mvm::OptimisticEditResult::pending &&
              optimistic_value == 90.0F,
          "slider does not snap back while its snapshot acknowledgement is pending");
    const auto acknowledged_edit = deadlock_mvm::ReconcileOptimisticEdit(
        90.0F, 1.1, 2.0, 0.001F, optimistic_value, optimistic_since);
    Check(acknowledged_edit == deadlock_mvm::OptimisticEditResult::acknowledged &&
              optimistic_since < 0.0,
          "slider returns to authoritative tracking after acknowledgement");
    deadlock_mvm::MarkOptimisticEdit(
        200.0F, 10.0F, 170.0F, 2.0, optimistic_value, optimistic_since);
    const auto timed_out_edit = deadlock_mvm::ReconcileOptimisticEdit(
        75.0F, 4.1, 2.0, 0.001F, optimistic_value, optimistic_since);
    Check(timed_out_edit == deadlock_mvm::OptimisticEditResult::timed_out &&
              optimistic_value == 75.0F && optimistic_since < 0.0,
          "slider fails back to the authoritative value after an unacknowledged edit");
    Check(deadlock_mvm::ResolveMenuPointerButtonDown(
              true, false, false, true) &&
              !deadlock_mvm::ResolveMenuPointerButtonDown(
                  false, true, true, true),
          "a physical held button independently drives only an open modal menu");
    Check(deadlock_mvm::OwnsMenuPointerMessages(true, false) &&
              deadlock_mvm::OwnsMenuPointerMessages(false, true) &&
              deadlock_mvm::OwnsMenuPointerMessages(true, true) &&
              !deadlock_mvm::OwnsMenuPointerMessages(false, false),
          "an open menu and the camera takeover both own double-click and tilt-wheel messages");

    using namespace deadlock_mvm;

    const auto rounded_tick_behind = InterpolatedReplayTick(
        1000, 100, 999.51 * kSource2ReplayTickInterval, kSource2ReplayTickInterval);
    const auto rounded_tick_ahead = InterpolatedReplayTick(
        1000, 100, 1000.49 * kSource2ReplayTickInterval, kSource2ReplayTickInterval);
    const auto next_rounded_tick = InterpolatedReplayTick(
        1001, 100, 1000.51 * kSource2ReplayTickInterval, kSource2ReplayTickInterval);
    Check(std::abs(rounded_tick_behind - 899.51) < 1e-9 &&
              std::abs(rounded_tick_ahead - 900.49) < 1e-9 &&
              std::abs(next_rounded_tick - 900.51) < 1e-9 &&
              rounded_tick_behind < rounded_tick_ahead &&
              rounded_tick_ahead < next_rounded_tick,
          "render-time replay clock stays continuous across Deadlock's nearest-tick rounding");
    Check(InterpolatedReplayTick(
              1000, 100, std::numeric_limits<double>::quiet_NaN(),
              kSource2ReplayTickInterval) == 900.0 &&
              InterpolatedReplayTick(
                  1000, 100, 1100.0 * kSource2ReplayTickInterval,
                  kSource2ReplayTickInterval) == 900.0 &&
              InterpolatedReplayTick(1000, 100, 1000.0 * kSource2ReplayTickInterval, 0.0) == 900.0 &&
              InterpolatedReplayTick(
                  1000, -1, 1000.5 * kSource2ReplayTickInterval,
                  kSource2ReplayTickInterval) == -1.0,
          "render-time replay clock fails closed for unavailable or incoherent clocks");
    constexpr auto acceptance_replay_tick = 146926;
    constexpr auto acceptance_offset = 7997;
    constexpr auto acceptance_engine_tick = acceptance_replay_tick + acceptance_offset;
    const auto acceptance_interval = static_cast<float>(kSource2ReplayTickInterval);
    const auto quarter_curtime = static_cast<float>(
        (acceptance_engine_tick + 0.25) * acceptance_interval);
    const auto three_quarter_curtime = static_cast<float>(
        (acceptance_engine_tick + 0.75) * acceptance_interval);
    const auto acceptance_quarter = InterpolatedReplayTick(
        acceptance_engine_tick, acceptance_offset, quarter_curtime, acceptance_interval);
    const auto acceptance_three_quarter = InterpolatedReplayTick(
        acceptance_engine_tick + 1, acceptance_offset, three_quarter_curtime,
        acceptance_interval);
    Check(acceptance_quarter >= acceptance_replay_tick + 0.20 &&
              acceptance_quarter <= acceptance_replay_tick + 0.30 &&
              acceptance_three_quarter > acceptance_quarter &&
              acceptance_three_quarter >= acceptance_replay_tick + 0.70 &&
              acceptance_three_quarter <= acceptance_replay_tick + 0.80,
          "fractional replay clock stays monotonic with float globals at the acceptance replay length");
    const MessageHeader valid{kProtocolMagic, kProtocolVersion, MessageType::get_status, 0, 7, 0};
    Check(ValidateHeader(valid), "valid header is accepted");
    auto bad = valid;
    bad.magic = 0;
    Check(!ValidateHeader(bad), "bad magic is rejected");
    bad = valid;
    bad.version = kProtocolVersion + 1;
    Check(!ValidateHeader(bad), "bad version is rejected");
    bad = valid;
    bad.payload_size = static_cast<std::uint32_t>(kMaxMessageBytes + 1);
    Check(!ValidateHeader(bad), "oversized payload is rejected");
    bad = valid;
    bad.replay_session_generation = 0x8000000000000000ULL;
    Check(!ValidateHeader(bad), "request replay generation must fit the signed managed domain");

    Check(sizeof(MessageHeader) == 28 &&
              offsetof(MessageHeader, replay_session_generation) == 20,
          "SMVM v16 request headers append replay-session provenance");
    Check(IsReplaySessionRequestCurrent(MessageType::set_camera_sample, 17, true, 17) &&
              !IsReplaySessionRequestCurrent(MessageType::set_camera_sample, 17, true, 18) &&
              !IsReplaySessionRequestCurrent(MessageType::set_camera_sample, 17, false, 0) &&
              IsReplaySessionRequestCurrent(MessageType::set_camera_sample, 0, false, 0) &&
              IsReplaySessionRequestCurrent(MessageType::get_status, 17, true, 18),
          "replay-scoped camera requests require exact snapshot provenance while generation zero stays unscoped");
    Check(IsReplayScopedCameraRequest(MessageType::enable_manual_camera) &&
              IsReplayScopedCameraRequest(MessageType::disable_manual_camera) &&
              IsReplayScopedCameraRequest(MessageType::set_campath_documents) &&
              IsReplayScopedCameraRequest(MessageType::set_roll_override) &&
              IsReplayScopedCameraRequest(MessageType::set_camera_sample) &&
              IsReplayScopedCameraRequest(MessageType::set_campath) &&
              IsReplayScopedCameraRequest(MessageType::clear_campath) &&
              IsReplayScopedCameraRequest(MessageType::set_editor_campath) &&
              IsReplayScopedCameraRequest(MessageType::clear_editor_campath) &&
              IsReplayScopedCameraRequest(MessageType::enable_override) &&
              IsReplayScopedCameraRequest(MessageType::disable_override) &&
              IsReplayScopedCameraRequest(MessageType::prepare_camera_observation) &&
              !IsReplayScopedCameraRequest(MessageType::update_smvm_snapshot) &&
              !IsReplayScopedCameraRequest(MessageType::shutdown),
          "camera-mutating and replay-document requests are replay-session scoped");

    auto manual_camera_owned = true;
    auto override_owned = true;
    auto active_campath = true;
    auto editor_campath = true;
    auto campath_documents = true;
    auto cinematic_armed = true;
    const auto invalidated = InvalidateReplaySessionStateIfChanged(
        true,
        17,
        18,
        [&]() {
            manual_camera_owned = false;
            override_owned = false;
            active_campath = false;
        },
        [&]() { editor_campath = false; },
        [&]() { campath_documents = false; },
        [&]() { cinematic_armed = false; });
    Check(invalidated && !manual_camera_owned && !override_owned && !active_campath &&
              !editor_campath && !campath_documents && !cinematic_armed,
          "same-pipe replay replacement synchronously invalidates all replay-A resident state");

    auto unchanged_callbacks = 0;
    const auto unchanged = InvalidateReplaySessionStateIfChanged(
        true,
        18,
        18,
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; });
    const auto first_snapshot = InvalidateReplaySessionStateIfChanged(
        false,
        0,
        18,
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; },
        [&]() { ++unchanged_callbacks; });
    Check(!unchanged && !first_snapshot && unchanged_callbacks == 0,
          "same generation and first snapshot publication preserve current resident state");

    Check(ExpectedPayloadSize(MessageType::set_camera_sample) == sizeof(CameraSample),
          "sample payload size is fixed");
    Check(ExpectedPayloadSize(MessageType::get_status) == 0, "status request has no payload");
    Check(sizeof(HeartbeatPayload) == 24, "heartbeat carries the replay clock calibration");
    Check(sizeof(SmvmSnapshotPayload) == 1368 &&
              offsetof(SmvmSnapshotPayload, recording_profile_ack_generation) == 728 &&
              offsetof(SmvmSnapshotPayload, replay_session_generation) == 736 &&
              offsetof(SmvmSnapshotPayload, movie_recording_flags) == 744 &&
              offsetof(SmvmSnapshotPayload, movie_recording_name) == 748 &&
              offsetof(SmvmSnapshotPayload, movie_recording_reserved) == 812 &&
              offsetof(SmvmSnapshotPayload, movie_recording_fps) == 816 &&
              offsetof(SmvmSnapshotPayload, movie_capture_pass_flags) == 828 &&
              offsetof(SmvmSnapshotPayload, custom_fog_start) == 840 &&
              offsetof(SmvmSnapshotPayload, movie_capture_path) == 912 &&
              offsetof(SmvmSnapshotPayload, movie_output_resolution) == 1104 &&
              offsetof(SmvmSnapshotPayload, movie_active_pass_flags) == 1108 &&
              offsetof(SmvmSnapshotPayload, movie_compositing_stage) == 1112 &&
              offsetof(SmvmSnapshotPayload, movie_capture_audio) == 1116 &&
              offsetof(SmvmSnapshotPayload, movie_expected_frame_count) == 1120 &&
              sizeof(StatusPayload) == 272,
          "SMVM v26 snapshot v15 and status layouts are fixed");
    Check(ExpectedPayloadSize(MessageType::set_roll_override) == sizeof(RollPayload),
          "roll override payload is one narrowly typed value");
    Check(ValidatePayloadSize(MessageType::prepare_camera_observation, 0),
          "passive camera observation request has no payload");
    Check(ValidatePayloadSize(MessageType::set_campath,
                              sizeof(CampathPayloadHeader) + (5 * sizeof(CampathKeyframe))),
          "bounded variable multi-keyframe payload size is accepted");
    Check(!ValidatePayloadSize(MessageType::set_campath,
                               sizeof(CampathPayloadHeader) + sizeof(CampathKeyframe)),
          "single-keyframe payload is rejected");
    Check(ValidatePayloadSize(MessageType::set_editor_campath,
                              sizeof(CampathPayloadHeader) + sizeof(CampathKeyframe)),
          "single-keyframe editor visualization payload is accepted");
    Check(ValidatePayloadSize(MessageType::update_smvm_snapshot, sizeof(SmvmSnapshotPayload)),
          "fixed SMVM snapshot payload is accepted");

    SmvmSnapshotPayload snapshot{};
    snapshot.snapshot_version = 14;
    snapshot.recording_profile_ack_generation = 0x1020304050607080ULL;
    snapshot.replay_session_generation = 17;
    snapshot.current_tick = -1;
    snapshot.total_ticks = -1;
    snapshot.timescale = 1.0;
    snapshot.fov_step = 1.0;
    snapshot.menu_key = 0x09;
    snapshot.add_key = static_cast<std::uint32_t>(SmvmInputCode::mouse_middle);
    snapshot.delete_key = 'L';
    snapshot.clean_view_key = 0x79;
    snapshot.restore_ui_key = 0x78;
    snapshot.roll_left_key = 'Z';
    snapshot.roll_right_key = 'C';
    snapshot.roll_reset_key = 'R';
    snapshot.movement_speed = 500.0;
    snapshot.boost_multiplier = 3.0;
    snapshot.precision_multiplier = 0.25;
    snapshot.mouse_sensitivity = 0.08;
    snapshot.smoothing = 0.0;
    snapshot.ui_scale = 1.0;
    snapshot.menu_opacity = 1.0;
    snapshot.path_label_scale = 1.0;
    snapshot.vconsole_port = 29000;
    snapshot.replay_bar_scale = 1.0;
    snapshot.replay_bar_opacity = 0.92;
    snapshot.status_hud_anchor = SmvmNotificationAnchor::top_right;
    snapshot.status_hud_scale = 1.0;
    snapshot.status_hud_opacity = 0.92;
    snapshot.movie_recording_fps = 60;
    snapshot.movie_recording_preset = MovieRecordingPreset::edit_sequence;
    snapshot.movie_output_mode = MovieOutputMode::image_sequence;
    snapshot.movie_capture_pass_flags = movie_capture_pass_beauty;
    snapshot.movie_output_resolution = MovieOutputResolution::game;
    snapshot.movie_active_pass_flags = movie_capture_pass_beauty;
    snapshot.movie_compositing_stage = MovieCompositingStage::none;
    snapshot.movie_capture_audio = 1;
    snapshot.custom_fog_start = 0.0;
    snapshot.custom_fog_end = 4000.0;
    snapshot.custom_fog_max_density = 0.65;
    snapshot.custom_fog_exponent = 1.0;
    snapshot.greenscreen_color_rgb = 0x00FF00u;
    Check(ValidateSmvmSnapshotPayload(snapshot), "well-formed immutable SMVM snapshot is accepted");
    snapshot.movie_compositing_stage = MovieCompositingStage::chroma;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "Chroma synchronization requires a nonzero World frame target");
    snapshot.movie_expected_frame_count = 722;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "Chroma synchronization accepts the bounded World frame target");
    snapshot.movie_compositing_stage = MovieCompositingStage::none;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "non-Chroma snapshots cannot leak a stale frame target");
    snapshot.movie_expected_frame_count = 0;
    const auto fog_layers = deadlock_mvm::BuildCustomFogLayers(
        100.0F, 3300.0F, 0.65F, 1.5F);
    Check(fog_layers.front().device_depth > fog_layers.back().device_depth &&
              fog_layers.front().incremental_alpha > 0.0F &&
              std::abs(deadlock_mvm::CompositeFogOpacity(fog_layers) - 0.65F) < 0.0001F,
          "native reversed-Z fog layers progress from near to far and reach the requested density");
    const auto immediate_fog = deadlock_mvm::BuildCustomFogLayers(
        -250.0F, 100.0F, 1.0F, 0.1F);
    Check(immediate_fog.front().device_depth == 1.0F &&
              deadlock_mvm::CompositeFogOpacity(immediate_fog) > 0.9999F,
          "native fog clamps an in-camera start and can fully cover far world pixels");
    const auto invalid_fog = deadlock_mvm::BuildCustomFogLayers(
        1000.0F, 100.0F, 0.8F, 1.0F);
    Check(deadlock_mvm::CompositeFogOpacity(invalid_fog) == 0.0F,
          "invalid native fog ranges fail transparent");
    snapshot.movie_capture_pass_flags = movie_capture_pass_none;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "movie snapshots cannot publish a zero-pass recording recipe");
    snapshot.movie_capture_pass_flags = movie_capture_pass_beauty;
    snapshot.movie_active_pass_flags = movie_capture_pass_none;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "movie snapshots cannot publish zero active passes");
    snapshot.movie_active_pass_flags = movie_capture_pass_beauty;
    snapshot.retired_camera_attachment_enabled = 1;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "retired player attachment state cannot re-enter the fixed snapshot");
    snapshot.retired_camera_attachment_enabled = 0;
    snapshot.movie_recording_flags = movie_recording_world_depth;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "native world-depth intent is accepted without inventing a console command");
    snapshot.movie_recording_flags |= movie_recording_armed;
    constexpr std::string_view capture_name{"capture_20260826_120000_000"};
    std::copy(capture_name.begin(), capture_name.end(), snapshot.movie_recording_name.begin());
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "armed cinematic recording requires a bounded DeadLockMVM capture name");
    snapshot.movie_recording_flags &= ~movie_recording_armed;
    snapshot.movie_recording_flags |= movie_recording_active;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "active recording preserves the same bounded DeadLockMVM capture name");
    snapshot.movie_recording_flags &= ~movie_recording_active;
    snapshot.movie_recording_flags |= movie_recording_finalizing;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "native WAV/TGA/AVI finalization preserves the bounded take name");
    snapshot.movie_recording_flags &= ~movie_recording_finalizing;
    snapshot.movie_recording_flags |= movie_recording_active;
    snapshot.movie_recording_flags |= movie_recording_armed;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "a movie recording cannot be armed and active simultaneously");
    snapshot.movie_recording_flags &= ~movie_recording_armed;
    snapshot.movie_recording_name.front() = '\0';
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "active recording without a capture name fails closed");
    snapshot.movie_recording_name = {};
    snapshot.movie_recording_flags = movie_recording_none;
    snapshot.movie_recording_preset = MovieRecordingPreset::greenscreen;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "dedicated greenscreen recording preset is protocol-valid");
    snapshot.movie_recording_preset = MovieRecordingPreset::edit_sequence;
    snapshot.movie_recording_flags = 1u << 31;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "unknown movie-recording flags fail closed");
    snapshot.movie_recording_flags = movie_recording_none;
    snapshot.movie_recording_reserved = 1;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "reserved movie-recording snapshot bytes must remain zero");
    snapshot.movie_recording_reserved = 0;
    Check(snapshot.roll_left_key == 'Z' && snapshot.roll_right_key == 'C' &&
              snapshot.roll_reset_key == 'R',
          "owner Z/C/R roll bindings survive native snapshot validation exactly");
    snapshot.flags = smvm_snapshot_replay_seek_in_progress;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "typed replay-seek transition flag is accepted without changing snapshot layout");
    snapshot.flags = smvm_snapshot_recording_profile_restore_pending;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "typed recording-profile restore debt is accepted without changing snapshot layout");
    snapshot.flags = smvm_snapshot_recording_profile_transaction_in_progress;
    Check(ValidateSmvmSnapshotPayload(snapshot),
          "typed recording-profile apply transaction is accepted without changing snapshot layout");
    snapshot.flags = 1u << 31;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "unknown SMVM snapshot flags fail closed");
    snapshot.flags = 0;
    snapshot.recording_profile_ack_generation = 0x8000000000000000ULL;
    Check(!ValidateSmvmSnapshotPayload(snapshot),
          "recording recovery acknowledgement must fit the signed action generation");
    snapshot.recording_profile_ack_generation = 0x1020304050607080ULL;
    snapshot.add_key = 0xDEADBEEFu;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "invalid SMVM input encoding is rejected");
    snapshot.add_key = 1u << 16;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "modifier without a base input is rejected");
    snapshot.add_key = static_cast<std::uint32_t>(SmvmInputCode::mouse_middle) | (1u << 16);
    Check(ValidateSmvmSnapshotPayload(snapshot), "modifier plus mouse binding is accepted");
    snapshot.forward_key = static_cast<std::uint32_t>(SmvmInputCode::mouse_middle);
    Check(!ValidateSmvmSnapshotPayload(snapshot), "manual held-input slots reject mouse bindings");
    snapshot.forward_key = 'W';
    Check(ValidateSmvmSnapshotPayload(snapshot), "manual held-input slots accept keyboard bindings");
    snapshot.playback_state = 15;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "out-of-range Campath playback state is rejected");
    snapshot.playback_state = 14;
    snapshot.start_failure = 19;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "out-of-range Campath failure reason is rejected");
    snapshot.start_failure = 18;
    Check(ValidateSmvmSnapshotPayload(snapshot), "typed terminal Campath state and failure are accepted");
    snapshot.flags = smvm_snapshot_camera_readable;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "camera-readable snapshot requires a valid sample");
    snapshot.camera = CameraSample{1, 2, 3, 4, 5, 0, 70};
    Check(ValidateSmvmSnapshotPayload(snapshot), "camera-readable snapshot accepts typed camera data");
    snapshot.campath_session = SmvmCampathSession::saved_path;
    snapshot.flags |= smvm_snapshot_campath_unsaved | smvm_snapshot_campath_recovery_available;
    Check(ValidateSmvmSnapshotPayload(snapshot), "typed Campath session and workspace flags are accepted");
    snapshot.campath_session = static_cast<SmvmCampathSession>(3);
    Check(!ValidateSmvmSnapshotPayload(snapshot), "out-of-range Campath session is rejected");
    snapshot.campath_session = SmvmCampathSession::no_path;
    snapshot.saved_document_count = kMaxCampathDocuments + 1;
    Check(!ValidateSmvmSnapshotPayload(snapshot), "out-of-range saved document count is rejected");
    snapshot.saved_document_count = 2;
    snapshot.flags &= ~(smvm_snapshot_campath_unsaved | smvm_snapshot_campath_recovery_available);
    Check(ValidateSmvmSnapshotPayload(snapshot), "bounded saved document count is accepted");

    const CameraSample stale_snapshot{1, 2, 3, 4, 5, 0, 70};
    const CameraSample rendered_frame{10, 20, 30, 12, 140, 27.5, 42.25};
    const auto selected_frame = SelectRenderCamera(stale_snapshot, rendered_frame, true);
    Check(selected_frame.fov == 42.25 && selected_frame.roll == 27.5 &&
              selected_frame.x == 10 && selected_frame.yaw == 140,
          "world projection and HUD select the same final rendered FOV/roll camera frame");
    const auto fallback_frame = SelectRenderCamera(stale_snapshot, {}, false);
    Check(fallback_frame.fov == 70 && fallback_frame.roll == 0 && fallback_frame.x == 1,
          "world projection and HUD fall back to the immutable snapshot together");

    Check(!ResolveLegacyMouseDelta(false, 0, 0, 120, 80, false).accepted,
          "first legacy mouse event seeds without jumping the camera");
    Check(!ResolveLegacyMouseDelta(true, 100, 100, 110, 94, true).accepted,
          "recent raw relative input always wins over the legacy fallback");
    const auto legacy_delta = ResolveLegacyMouseDelta(true, 100, 100, 110, 94, false);
    Check(legacy_delta.accepted && legacy_delta.x == 10 && legacy_delta.y == -6,
          "bounded legacy mouse motion remains available when raw SDL packets are absent");
    const auto raw_canonical = NormalizeRawMouseDelta(10, -6);
    const auto fallback_canonical = NormalizeFallbackMouseDelta(legacy_delta.x, legacy_delta.y);
    Check(raw_canonical.look_right == fallback_canonical.look_right &&
              raw_canonical.look_up == fallback_canonical.look_up &&
              raw_canonical.look_right == 10 && raw_canonical.look_up == 6,
          "Raw Input and fallback normalize to one physical right/up convention");
    Check(!ResolveLegacyMouseDelta(true, 100, 100, 900, 100, false).accepted,
          "absolute cursor warps cannot jump the fallback camera");
    std::atomic<bool> discard_next_fallback{true};
    Check(!ShouldApplyFallbackMouseSample(false, 100, 175, discard_next_fallback) &&
              discard_next_fallback.load(std::memory_order_acquire),
          "rejected fallback samples preserve the post-menu reacquisition guard");
    Check(!ShouldApplyFallbackMouseSample(true, 110, 175, discard_next_fallback) &&
              !discard_next_fallback.load(std::memory_order_acquire),
          "an accepted recenter packet is discarded during the fallback settle window");
    Check(!ShouldApplyFallbackMouseSample(true, 140, 175, discard_next_fallback),
          "a delayed legacy recenter echo is also discarded during the settle window");
    Check(ShouldApplyFallbackMouseSample(true, 176, 175, discard_next_fallback),
          "the first fallback sample after the recenter queue settles is usable immediately");
    std::atomic<bool> no_recenter_packet{true};
    Check(!ShouldApplyFallbackMouseSample(true, 176, 175, no_recenter_packet) &&
              !no_recenter_packet.load(std::memory_order_acquire) &&
              ShouldApplyFallbackMouseSample(true, 177, 175, no_recenter_packet),
          "without a settle-window packet the original one-sample fallback guard remains");

    Check(sizeof(CampathDocumentEntry) == 144, "Campath document entry layout is fixed");
    Check(ValidatePayloadSize(MessageType::set_campath_documents,
                              8 + (3 * sizeof(CampathDocumentEntry))),
          "bounded Campath document list payload is accepted");
    Check(!ValidatePayloadSize(MessageType::set_campath_documents,
                               8 + (kMaxCampathDocuments + 1) * sizeof(CampathDocumentEntry)),
          "oversized Campath document list payload is rejected");
    Check(!ValidatePayloadSize(MessageType::set_campath_documents, 8 + 7),
          "misaligned Campath document list payload is rejected");

    CameraSample sample{100, -200, 300, 5, 120, 0, 70};
    Check(ValidateSample(sample), "cinematic sample is accepted");
    Check(ValidateRoll(15.0) && ValidateRoll(-15.0), "proven cinematic roll values are accepted");
    Check(!ValidateRoll(181.0), "out-of-range roll fails closed");
    sample.x = kMaxWorldCoordinate + 1;
    Check(!ValidateSample(sample), "out-of-world position is rejected");
    sample = CameraSample{0, 0, 0, 90, 0, 0, 70};
    Check(!ValidateSample(sample), "out-of-range pitch is rejected");
    sample = CameraSample{0, 0, 0, 0, 0, 0, kMaxFov + 1};
    Check(!ValidateSample(sample), "out-of-range FOV is rejected");
    sample = CameraSample{0, 0, 0, 0, std::numeric_limits<double>::quiet_NaN(), 0, 70};
    Check(!ValidateSample(sample), "non-finite sample is rejected");

    ManualCameraTuning tuning{};
    ManualCameraMotion motion{};
    motion.forward = 1.0;
    motion.right = 1.0;
    const auto diagonal = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, tuning, 1.0);
    Check(std::abs(std::hypot(diagonal.x, diagonal.y) - tuning.movement_speed * 0.1) < 1e-8,
          "manual diagonal movement is normalized and frame time is bounded");
    motion = {};
    motion.look_right = 500.0;
    motion.look_up = 2000.0;
    motion.roll = 10.0;
    motion.wheel_steps = 100.0;
    const auto rotated = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 179, 0, 70}, motion, tuning, 1.0 / 60.0);
    const auto rotation_safe = rotated.yaw >= -180.0 && rotated.yaw <= 180.0 &&
        std::abs(rotated.pitch + 89.0) < 1e-8 &&
        std::abs(rotated.roll - 7.5) < 1e-8 &&
        std::abs(rotated.fov - kMinFov) < 1e-8;
    Check(rotation_safe, "manual rotation wraps yaw and clamps pitch, roll, and FOV safely");
    motion = {};
    motion.reset_roll = true;
    const auto reset = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 42, 70}, motion, tuning, 1.0 / 60.0);
    Check(reset.roll == 0.0, "manual roll reset is deterministic");
    motion = {};
    motion.forward = 1.0;
    motion.roll = 1.0;
    const auto one_frame = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, tuning, 1.0 / 30.0);
    const auto half_frame = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, tuning, 1.0 / 60.0);
    const auto two_frames = ApplyManualCameraMotion(half_frame, motion, tuning, 1.0 / 60.0);
    Check(std::abs(one_frame.x - two_frames.x) < 1e-8 &&
              std::abs(one_frame.roll - two_frames.roll) < 1e-8,
          "manual held motion is frame-rate invariant across equivalent elapsed time");
    auto inverted_tuning = tuning;
    inverted_tuning.invert_y = true;
    inverted_tuning.invert_fov = true;
    motion = {};
    motion.look_up = 10.0;
    motion.wheel_steps = 2.0;
    const auto inverted = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, inverted_tuning, 1.0 / 60.0);
    Check(inverted.pitch > 0.0 && inverted.fov > 70.0,
          "manual camera honors invert-Y and inverted FOV wheel direction");
    const auto typed_fov = ApplyTypedManualFov(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, 37.5);
    const auto rejected_typed_fov = ApplyTypedManualFov(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, 200.0);
    Check(std::abs(typed_fov.fov - 37.5) < 0.0001 &&
              std::abs(rejected_typed_fov.fov - 70.0) < 0.0001,
          "typed FOV applies an exact validated value to the rendered manual camera");

    ManualCameraMotion right_look{};
    right_look.look_right = 10.0;
    const auto looked_right = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, right_look, tuning, 0.0);
    ManualCameraMotion left_look{};
    left_look.look_right = -10.0;
    const auto looked_left = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, left_look, tuning, 0.0);
    Check(looked_right.yaw < 0.0 && looked_left.yaw > 0.0,
          "positive canonical X turns rendered Yaw right and negative X turns left");

    ManualCameraMotion up_look{};
    up_look.look_up = 10.0;
    const auto looked_up = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, up_look, tuning, 0.0);
    ManualCameraMotion down_look{};
    down_look.look_up = -10.0;
    const auto looked_down = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, down_look, tuning, 0.0);
    auto only_y_inverted = tuning;
    only_y_inverted.invert_y = true;
    const auto inverted_up = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, up_look, only_y_inverted, 0.0);
    const auto inverted_right = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, right_look, only_y_inverted, 0.0);
    Check(looked_up.pitch < 0.0 && looked_down.pitch > 0.0 && inverted_up.pitch > 0.0 &&
              std::abs(inverted_right.yaw - looked_right.yaw) < 1e-9,
          "physical mouse up renders upward and Invert Y changes vertical only");

    constexpr FreeCameraInputReadiness all_ready{true, true, true, true, true, true, true};
    auto mouse_missing = all_ready;
    mouse_missing.raw_input_ready = false;
    Check(all_ready.FullyReady() && !mouse_missing.FullyReady() &&
              mouse_missing.KeyboardReady() && !mouse_missing.MouseReady() &&
              mouse_missing.PartiallyReady() && !all_ready.PartiallyReady(),
          "keyboard-only readiness stays usable but remains an explicit partial input state");
    constexpr auto replay_paused = true;
    Check(replay_paused &&
              CanConsumeFreeCameraKeyboardInput(false, true, true, mouse_missing) &&
              CanConsumeFreeCameraInput(false, true, true, mouse_missing) &&
              !CanConsumeFreeCameraMouseInput(false, true, true, mouse_missing),
          "paused Free Camera consumes keyboard motion while unavailable mouse input stays gated");
    Check(!CanConsumeFreeCameraInput(false, true, true, all_ready, true) &&
              !CanConsumeFreeCameraKeyboardInput(false, true, true, all_ready, true) &&
              !CanConsumeFreeCameraMouseInput(false, true, true, all_ready, true),
          "Free Camera motion is frozen across replay seek and camera rebase work");
    Check(ResolveRecordingEscapeShortcut(true, true, false, true) ==
              RecordingEscapeAction::stop_active_take &&
              ResolveRecordingEscapeShortcut(true, true, true, false) ==
              RecordingEscapeAction::cancel_armed_take &&
              ResolveRecordingEscapeShortcut(true, true, false, false) ==
              RecordingEscapeAction::none &&
              ResolveRecordingEscapeShortcut(true, false, false, true) ==
              RecordingEscapeAction::none &&
              ResolveRecordingEscapeShortcut(false, true, false, true) ==
              RecordingEscapeAction::none,
          "plain Escape stops or cancels a movie take before normal camera-exit routing");
    Check(ResolveManualCameraShortcut(true, false, false, true, false, false, false) ==
              ManualCameraShortcutAction::enter_or_reacquire &&
              ResolveManualCameraShortcut(true, false, false, true, false, true, false) ==
              ManualCameraShortcutAction::enter_or_reacquire,
          "F2 enters or reacquires and never becomes a toggle-off action");
    Check(ResolveManualCameraShortcut(false, true, false, true, false, true, true) ==
              ManualCameraShortcutAction::exit &&
              ResolveManualCameraShortcut(false, true, true, true, false, true, true) ==
              ManualCameraShortcutAction::none,
          "Escape exits owned Free Camera only while the editor menu is closed");
    Check(ResolveManualCameraShortcut(false, true, false, true, true, true, false) ==
              ManualCameraShortcutAction::exit &&
              ResolveManualCameraShortcut(false, true, false, true, false, true, false) ==
              ManualCameraShortcutAction::exit &&
              ResolveManualCameraShortcut(false, true, false, true, false, false, true) ==
              ManualCameraShortcutAction::none,
          "Escape follows durable CameraOwned intent through path, restore, and pending states");
    Check(ResolveManualCameraShortcut(true, false, false, true, true, true, true) ==
              ManualCameraShortcutAction::consume &&
              ResolveManualCameraShortcut(true, false, false, true, false, true, true) ==
              ManualCameraShortcutAction::consume,
          "the Enter Free Camera binding is swallowed during path and restore ownership");
    Check(ResolveManualCameraShortcut(true, false, false, true, false, true, false) ==
              ManualCameraShortcutAction::enter_or_reacquire,
          "F2 explicitly retries durable pending Free Camera acquisition");
    Check(HasSmvmCameraInputTakeover(true, true) &&
              !HasSmvmCameraInputTakeover(true, false) &&
              !HasSmvmCameraInputTakeover(false, true),
          "input takeover spans every CameraOwned transition and fails closed otherwise");
    Check(HasSmvmManualCameraOwnership(true, true) &&
              !HasSmvmManualCameraOwnership(true, false) &&
              !HasSmvmManualCameraOwnership(false, true),
          "shot editing and manual motion require both requested and active SMVM camera state");
    Check(ResolveHeldManualBinding(false, true, true, true, true, true) &&
              !ResolveHeldManualBinding(false, true, false, true, true, false) &&
              ResolveHeldManualBinding(true, false, false, true, true, true),
          "release-armed polling supplements routed Z/C/R events without accepting pre-held keys");
    Check(ShouldReacquireFreeCameraInputAfterMenu(true, false, true, true) &&
              !ShouldReacquireFreeCameraInputAfterMenu(false, false, true, true) &&
              !ShouldReacquireFreeCameraInputAfterMenu(true, false, false, true),
          "only an OPEN to CLOSED transition with requested active Free Camera reacquires input");
    Check(ShouldRetryManualPointerAcquisition(true, false, false, false, 250, 250) &&
              ShouldRetryManualPointerAcquisition(true, false, true, false, 500, 250) &&
              !ShouldRetryManualPointerAcquisition(true, false, true, true, 500, 250) &&
              !ShouldRetryManualPointerAcquisition(true, true, false, false, 500, 250) &&
              !ShouldRetryManualPointerAcquisition(true, false, false, false, 249, 250),
          "pointer health checks retry only a due, degraded live route");
    const auto acquisition_reset = ResetMouseAcquisition();
    Check(acquisition_reset.accumulated_look_right == 0 &&
              acquisition_reset.accumulated_look_up == 0 &&
              acquisition_reset.raw_timestamp_ms == 0 &&
              acquisition_reset.fallback_timestamp_ms == 0 &&
              !acquisition_reset.fallback_seeded &&
              acquisition_reset.discard_next_fallback_sample,
          "input reacquisition clears stale deltas/timestamps and requests one fresh fallback sample");
    FreeCameraMenuLifecycle lifecycle{};
    lifecycle.free_camera_requested = true;
    lifecycle.free_camera_active = true;
    lifecycle.readiness = all_ready;
    const CameraSample retained_composition{123, -1177, 473.2, -7.38, 95.8, 15, 40};
    auto composition = retained_composition;
    auto repeated_transitions_ready = lifecycle.CanConsume();
    for (auto cycle = 0; cycle < 20; ++cycle) {
        lifecycle.mouse = {19, -7, 101, 202, true, false};
        lifecycle.OpenMenu();
        repeated_transitions_ready = repeated_transitions_ready &&
            lifecycle.menu_open && !lifecycle.CanConsume() && !lifecycle.readiness.FullyReady() &&
            lifecycle.mouse.accumulated_look_right == 0 &&
            lifecycle.mouse.accumulated_look_up == 0 &&
            lifecycle.mouse.raw_timestamp_ms == 0 &&
            lifecycle.mouse.fallback_timestamp_ms == 0 &&
            !lifecycle.mouse.fallback_seeded &&
            lifecycle.mouse.discard_next_fallback_sample;
        repeated_transitions_ready = repeated_transitions_ready &&
            lifecycle.CloseMenu(all_ready) && lifecycle.CanConsume() &&
            composition.x == retained_composition.x &&
            composition.y == retained_composition.y &&
            composition.z == retained_composition.z &&
            composition.pitch == retained_composition.pitch &&
            composition.yaw == retained_composition.yaw &&
            composition.roll == retained_composition.roll &&
            composition.fov == retained_composition.fov;
    }
    Check(repeated_transitions_ready && lifecycle.successful_reacquisitions == 20,
          "twenty mutable OPEN to CLOSED cycles suspend, reset, reacquire, and retain composition");
    lifecycle.OpenMenu();
    Check(lifecycle.CloseMenu(mouse_missing) && lifecycle.CanConsume() &&
              lifecycle.readiness.KeyboardReady() && !lifecycle.readiness.MouseReady(),
          "menu close restores paused keyboard control even when mouse reacquisition is incomplete");
    lifecycle.OpenMenu();
    Check(lifecycle.CloseMenu(all_ready) && lifecycle.CanConsume(),
          "retry restores a fully consumable Free Camera input route");
    motion = {};
    motion.forward = 1.0;
    auto boosted_tuning = tuning;
    boosted_tuning.movement_speed *= 4.0;
    auto precision_tuning = tuning;
    precision_tuning.movement_speed *= 0.2;
    const auto base_move = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, tuning, 1.0 / 60.0);
    const auto boosted_move = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, boosted_tuning, 1.0 / 60.0);
    const auto precision_move = ApplyManualCameraMotion(
        CameraSample{0, 0, 0, 0, 0, 0, 70}, motion, precision_tuning, 1.0 / 60.0);
    Check(std::abs(boosted_move.x - (base_move.x * 4.0)) < 1e-8 &&
              std::abs(precision_move.x - (base_move.x * 0.2)) < 1e-8,
          "manual boost and precision multipliers scale movement deterministically");
    Check(std::abs(AdjustManualCameraSpeed(600.0, true) - 750.0) < 1e-9 &&
              std::abs(AdjustManualCameraSpeed(750.0, false) - 600.0) < 1e-9 &&
              AdjustManualCameraSpeed(10000.0, true) == 10000.0 &&
              AdjustManualCameraSpeed(1.0, false) == 1.0,
          "minus and plus camera-speed steps are reciprocal and bounded");
    Check(deadlock_mvm::CameraSpeedModifiersMatch(0, 0) &&
              deadlock_mvm::CameraSpeedModifiersMatch(0, 4) &&
              deadlock_mvm::CameraSpeedModifiersMatch(4, 0) &&
              deadlock_mvm::CameraSpeedModifiersMatch(1, 5) &&
              !deadlock_mvm::CameraSpeedModifiersMatch(0, 1) &&
              !deadlock_mvm::CameraSpeedModifiersMatch(1, 0) &&
              !deadlock_mvm::CameraSpeedModifiersMatch(2, 8),
          "minus and plus camera-speed bindings tolerate Shift but not other modifiers");
    Check(ResolveMovieMakerShortcut(true, false, false, false, true, false, true) ==
              MovieMakerShortcutAction::toggle_replay_pause &&
              ResolveMovieMakerShortcut(false, false, true, false, true, true, true) ==
                  MovieMakerShortcutAction::decrease_camera_speed &&
              ResolveMovieMakerShortcut(false, false, false, true, true, true, true) ==
                  MovieMakerShortcutAction::increase_camera_speed &&
              ResolveMovieMakerShortcut(false, false, false, true, true, true, false) ==
                  MovieMakerShortcutAction::none,
          "fixed N and minus/plus shortcuts resolve only in their owned product states");
    using deadlock_mvm::PlaybackSpeedShortcutAction;
    using deadlock_mvm::ResolvePlaybackSpeedShortcut;
    using deadlock_mvm::StepPlaybackSpeedPreset;
    Check(ResolvePlaybackSpeedShortcut(false, true, true, false, false, true) ==
              PlaybackSpeedShortcutAction::faster &&
              ResolvePlaybackSpeedShortcut(true, false, true, false, false, true) ==
                  PlaybackSpeedShortcutAction::slower &&
              ResolvePlaybackSpeedShortcut(false, true, true, true, false, true) ==
                  PlaybackSpeedShortcutAction::none &&
              ResolvePlaybackSpeedShortcut(false, true, true, false, true, true) ==
                  PlaybackSpeedShortcutAction::none &&
              ResolvePlaybackSpeedShortcut(false, true, true, false, false, false) ==
                  PlaybackSpeedShortcutAction::none &&
              ResolvePlaybackSpeedShortcut(false, true, false, false, false, true) ==
                  PlaybackSpeedShortcutAction::none,
          "playback arrows defer to menu and text ownership and require an active replay");
    const auto quarter_faster = StepPlaybackSpeedPreset(
        0.25, PlaybackSpeedShortcutAction::faster);
    const auto half_faster = StepPlaybackSpeedPreset(
        0.5, PlaybackSpeedShortcutAction::faster);
    const auto normal_faster = StepPlaybackSpeedPreset(
        1.0, PlaybackSpeedShortcutAction::faster);
    const auto double_faster = StepPlaybackSpeedPreset(
        2.0, PlaybackSpeedShortcutAction::faster);
    const auto quadruple_slower = StepPlaybackSpeedPreset(
        4.0, PlaybackSpeedShortcutAction::slower);
    const auto normal_slower = StepPlaybackSpeedPreset(
        1.0, PlaybackSpeedShortcutAction::slower);
    Check(quarter_faster == 0.5 && half_faster == 1.0 && normal_faster == 2.0 &&
              double_faster == 4.0 && quadruple_slower == 2.0 && normal_slower == 0.5,
          "left and right arrows traverse all five playback presets symmetrically");
    Check(StepPlaybackSpeedPreset(0.3, PlaybackSpeedShortcutAction::faster) == 0.5 &&
              StepPlaybackSpeedPreset(0.3, PlaybackSpeedShortcutAction::slower) == 0.25 &&
              !StepPlaybackSpeedPreset(4.0, PlaybackSpeedShortcutAction::faster).has_value() &&
              !StepPlaybackSpeedPreset(0.25, PlaybackSpeedShortcutAction::slower).has_value() &&
              !StepPlaybackSpeedPreset(
                  std::numeric_limits<double>::quiet_NaN(),
                  PlaybackSpeedShortcutAction::faster).has_value(),
          "playback preset stepping handles custom values, endpoints, and invalid state safely");

    const CampathPayloadHeader path_header{
        3, CampathInterpolation::smooth, CampathEasing::ease_in_out,
        CampathEndBehavior::stop_and_release};
    std::array<CampathKeyframe, 3> path{{
        {100, {0, 0, 0, 5, 350, 0, 35}},
        {200, {100, 200, 300, -15, 10, 0, 70}},
        {350, {150, 250, 400, 0, 40, 0, 40}},
    }};
    Check(ValidateCampath(path_header, path.data()), "ordered typed multi-keyframe Campath is accepted");
    path[1].demo_tick = 100;
    Check(!ValidateCampath(path_header, path.data()), "Campath rejects duplicate or reversed ticks");

    const auto linear = EvaluateLinearCamera(
        CameraSample{0, 0, 0, 5, 350, 0, 35},
        CameraSample{100, 200, 300, -15, 10, 0, 70}, 0.5);
    Check(std::abs(linear.x - 50.0) < 1e-9 && std::abs(linear.yaw) < 1e-9 &&
          std::abs(linear.fov - 52.5) < 1e-9,
          "linear camera uses shortest rotation and interpolates FOV");

    const CameraSample p1{0, 0, 0, 0, 350, 0, 30};
    const CameraSample p2{100, 50, 25, 10, 10, 0, 65};
    const auto smooth_start = EvaluateSmoothCamera(ReflectCamera(p1, p2), p1, p2, p2, 0.0);
    const auto smooth_end = EvaluateSmoothCamera(p1, p1, p2, ReflectCamera(p2, p1), 1.0);
    Check(std::abs(smooth_start.x - p1.x) < 1e-8 && std::abs(smooth_start.yaw + 10.0) < 1e-8,
          "smooth interpolation starts exactly at the keyframe");
    Check(std::abs(smooth_end.x - p2.x) < 1e-8 && std::abs(smooth_end.yaw - p2.yaw) < 1e-8,
          "smooth interpolation ends exactly at the keyframe without a rotation flip");

    const std::array<CampathKeyframe, 4> cinematic_path{{
        {0, {0, 0, 0, 0, 350, 0, 60}},
        {100, {100, 40, 20, 5, 5, 10, 65}},
        {260, {180, 140, 50, -10, 45, 20, 50}},
        {500, {260, 160, 100, 0, 90, 0, 70}},
    }};
    const auto evaluate_tick = [&cinematic_path](const double tick) {
        auto segment = 0u;
        while (segment + 2 < cinematic_path.size() &&
               tick > cinematic_path[segment + 1].demo_tick)
            ++segment;
        const auto span = cinematic_path[segment + 1].demo_tick -
                          cinematic_path[segment].demo_tick;
        const auto amount = (tick - static_cast<double>(cinematic_path[segment].demo_tick)) /
                            static_cast<double>(span);
        return EvaluateCampathCamera(
            cinematic_path.data(),
            static_cast<std::uint32_t>(cinematic_path.size()),
            segment,
            amount,
            CampathInterpolation::smooth,
            CampathEasing::ease_in_out);
    };
    const auto before_key = evaluate_tick(259);
    const auto at_key = evaluate_tick(260);
    const auto after_key = evaluate_tick(261);
    const auto at_whole_render_tick = evaluate_tick(100.0);
    const auto at_half_render_tick = evaluate_tick(100.5);
    const auto at_next_render_tick = evaluate_tick(101.0);
    Check(std::hypot(
              at_half_render_tick.x - at_whole_render_tick.x,
              at_half_render_tick.y - at_whole_render_tick.y) > 0.01 &&
              std::hypot(
                  at_next_render_tick.x - at_half_render_tick.x,
                  at_next_render_tick.y - at_half_render_tick.y) > 0.01,
          "Campath evaluation advances between integer demo ticks");
    const auto incoming_x = at_key.x - before_key.x;
    const auto outgoing_x = after_key.x - at_key.x;
    const auto incoming_y = at_key.y - before_key.y;
    const auto outgoing_y = after_key.y - at_key.y;
    Check(std::hypot(incoming_x - outgoing_x, incoming_y - outgoing_y) < 0.05 &&
              std::hypot(incoming_x, incoming_y) > 0.05,
          "whole-path smoothing preserves non-zero continuous velocity through keyframes");
    const auto first_step = evaluate_tick(1);
    const auto second_step = evaluate_tick(2);
    const auto penultimate_step = evaluate_tick(499);
    const auto final_step = evaluate_tick(500);
    Check(std::hypot(first_step.x, first_step.y) <
              std::hypot(second_step.x - first_step.x, second_step.y - first_step.y) &&
              std::hypot(final_step.x - penultimate_step.x, final_step.y - penultimate_step.y) <
              std::hypot(penultimate_step.x - evaluate_tick(498).x,
                         penultimate_step.y - evaluate_tick(498).y),
          "whole-path smoothing accelerates and decelerates only at path endpoints");
}

void SliderWidgetTests() {
    auto* context = ImGui::CreateContext();
    Check(context != nullptr, "headless Dear ImGui slider test creates a context");
    if (context == nullptr)
        return;
    ImGui::SetCurrentContext(context);
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(800.0F, 600.0F);
    io.DeltaTime = 1.0F / 60.0F;
    deadlock_mvm::smvm_theme::Fonts fonts{};
    const auto fonts_ready = deadlock_mvm::smvm_theme::RebuildFontAtlas(fonts, 1.0F);
    Check(fonts_ready && io.Fonts->Build(),
          "headless slider test builds the same SMVM font atlas");
    deadlock_mvm::smvm_theme::ApplySmvmStyle(1.0F);

    auto current = 1000.0F;
    auto output = current;
    auto changed = false;
    ImVec2 track_min{};
    ImVec2 track_max{};
    const auto frame = [&](const ImVec2 mouse, const bool down) {
        io.AddMousePosEvent(mouse.x, mouse.y);
        io.AddMouseButtonEvent(ImGuiMouseButton_Left, down);
        io.DeltaTime = 1.0F / 60.0F;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0F, 0.0F));
        ImGui::SetNextWindowSize(ImVec2(620.0F, 100.0F));
        ImGui::Begin(
            "slider-test",
            nullptr,
            ImGuiWindowFlags_NoTitleBar |
                ImGuiWindowFlags_NoResize |
                ImGuiWindowFlags_NoMove |
                ImGuiWindowFlags_NoSavedSettings);
        output = current;
        changed = deadlock_mvm::smvm_theme::SliderInput(
            "world-range",
            current,
            0.0F,
            12000.0F,
            output,
            "%.1f",
            true,
            nullptr);
        track_min = ImGui::GetItemRectMin();
        track_max = ImGui::GetItemRectMax();
        ImGui::End();
        ImGui::Render();
        if (changed)
            current = output;
    };

    frame(ImVec2(0.0F, 0.0F), false);
    const auto center = ImVec2(
        (track_min.x + track_max.x) * 0.5F,
        (track_min.y + track_max.y) * 0.5F);
    frame(center, false);
    frame(center, true);
    const auto centered_output = output;
    Check(changed && std::fabs(centered_output - 6000.0F) < 1.0F,
          "the production slider maps a press to the absolute track position");
    frame(ImVec2(center.x + 60.0F, center.y), true);
    Check(changed && output > centered_output,
          "the production slider changes during a synthetic held drag");
    frame(ImVec2(center.x + 60.0F, center.y), false);
    frame(ImVec2(center.x - 60.0F, center.y), false);
    Check(!changed,
          "the production slider stops changing after the held drag releases");
    ImGui::DestroyContext(context);
}

void D3D11ContextHookPolicyTests() {
    using deadlock_mvm::D3D11ContextInterfaceVersion;
    Check(deadlock_mvm::D3D11ContextVtableEntryCount(
              D3D11ContextInterfaceVersion::base) == 115,
          "base D3D11 context shadow preserves all 115 entries");
    Check(deadlock_mvm::D3D11ContextVtableEntryCount(
              D3D11ContextInterfaceVersion::context4) == 149,
          "Context4 shadow preserves all inherited and extended entries");
    constexpr auto depth_mask = 0x0Eu;
    Check(deadlock_mvm::NeedsDepthContextObservation(
              true, false, false, 0x02u, 0x02u, depth_mask),
          "depth observation arms before cinematic playback begins");
    Check(deadlock_mvm::NeedsDepthContextObservation(
              false, true, false, 0x08u, 0x08u, depth_mask),
          "depth observation remains active throughout a depth-key take");
    Check(deadlock_mvm::NeedsDepthContextObservation(
              false, false, true, 0x0Fu, 0x01u, depth_mask),
          "depth observation survives the synchronized World-to-Chroma gap");
    Check(!deadlock_mvm::NeedsDepthContextObservation(
              true, false, false, 0x01u, 0x01u, depth_mask),
          "beauty-only takes do not install the context observer");
    Check(!deadlock_mvm::NeedsDepthContextObservation(
              false, false, false, 0x0Eu, 0x0Eu, depth_mask),
          "depth observer is withdrawn outside an armed or active take");
    Check(!deadlock_mvm::NeedsDepthContextObservation(
              false, false, true, 0x01u, 0x0Eu, depth_mask),
          "beauty-only compositing selection does not retain the observer");
}

void PipeAcceptPolicyTests() {
    using deadlock_mvm::InitialPipeAcceptAction;
    using deadlock_mvm::PipeAcceptProgress;

    Check(deadlock_mvm::ResolveInitialPipeAcceptAction(
              PipeAcceptProgress::pending, false, 0) == InitialPipeAcceptAction::wait,
          "initial pipe accept waits while pending inside its deadline");
    Check(deadlock_mvm::ResolveInitialPipeAcceptAction(
              PipeAcceptProgress::connected, true,
              deadlock_mvm::kInitialPipeAcceptTimeoutMilliseconds) ==
              InitialPipeAcceptAction::accept,
          "a proven pipe connection wins a simultaneous shutdown or deadline race");
    Check(deadlock_mvm::ResolveInitialPipeAcceptAction(
              PipeAcceptProgress::failed, false, 0) == InitialPipeAcceptAction::fail,
          "a failed pipe accept is retried without pretending it connected");
    Check(deadlock_mvm::ResolveInitialPipeAcceptAction(
              PipeAcceptProgress::pending, true, 0) ==
              InitialPipeAcceptAction::cancel_for_shutdown,
          "shutdown cancels a pending initial pipe accept");
    Check(deadlock_mvm::ResolveInitialPipeAcceptAction(
              PipeAcceptProgress::pending, false,
              deadlock_mvm::kInitialPipeAcceptTimeoutMilliseconds) ==
              InitialPipeAcceptAction::cancel_for_timeout,
          "the initial pipe accept cancels exactly at its bounded deadline");
    Check(deadlock_mvm::InitialPipeAcceptWaitMilliseconds(0) ==
              deadlock_mvm::kInitialPipeAcceptPollMilliseconds &&
              deadlock_mvm::InitialPipeAcceptWaitMilliseconds(
                  deadlock_mvm::kInitialPipeAcceptTimeoutMilliseconds - 1) == 1 &&
              deadlock_mvm::InitialPipeAcceptWaitMilliseconds(
                  deadlock_mvm::kInitialPipeAcceptTimeoutMilliseconds) == 0,
          "initial pipe accept wait slices stay responsive and inside the deadline");
}

[[nodiscard]] bool SuppressPresentationForMappedImageTest() noexcept {
    return true;
}

void InstalledClientTargetTests() {
    std::array<wchar_t, 32768> path{};
    const auto length = GetEnvironmentVariableW(
        L"DEADLOCK_MVM_TEST_CLIENT_DLL",
        path.data(),
        static_cast<DWORD>(path.size()));
    if (length == 0)
        return;
    Check(length < path.size(), "installed client validation path fits the fixed buffer");
    if (length >= path.size())
        return;
    // Movie fog no longer relies on volatile engine/client console strings or
    // map entities. The portable layer-policy tests above validate its typed
    // reversed-Z compositor; this exact-client gate remains scoped to the
    // client hooks that actually depend on the installed image.
    const auto client = LoadLibraryExW(
        path.data(),
        nullptr,
        DONT_RESOLVE_DLL_REFERENCES);
    Check(client != nullptr, "installed client image maps for read-only target validation");
    if (client == nullptr)
        return;
    Check(deadlock_mvm::CanResolveTrooperHealthbarHook(client),
          "installed client resolves exact lane and neutral creep health-particle hook slots");
    Check(deadlock_mvm::CanResolveTowerOutlineHooks(client),
          "installed client resolves exact tower outline-policy hook slots");
    Check(deadlock_mvm::CanResolveTowerFadeOverride(client),
          "installed client resolves exact tower near-opacity ConVar object");
    Check(deadlock_mvm::InstallTrooperHealthbarHook(
              client, &SuppressPresentationForMappedImageTest),
          "mapped installed client transactionally publishes all creep healthbar hooks");
    Check(deadlock_mvm::IsTrooperHealthbarHookInstalled(),
          "mapped installed client reports creep healthbar hook ownership");
    Check(deadlock_mvm::InstallTowerOutlineHooks(
              client, &SuppressPresentationForMappedImageTest),
          "mapped installed client transactionally publishes all tower outline hooks");
    Check(deadlock_mvm::AreTowerOutlineHooksInstalled(),
          "mapped installed client reports tower outline hook ownership");
    Check(deadlock_mvm::InstallTowerFadeOverride(
              client, &SuppressPresentationForMappedImageTest),
          "mapped installed client publishes the tower near-opacity override owner");
    Check(deadlock_mvm::IsTowerFadeOverrideInstalled(),
          "mapped installed client reports tower near-opacity override ownership");
    Check(deadlock_mvm::RemoveTowerFadeOverride(),
          "mapped installed client removes an inactive tower near-opacity override");
    Check(!deadlock_mvm::IsTowerFadeOverrideInstalled(),
          "mapped installed client clears tower near-opacity override ownership");
    Check(deadlock_mvm::RemoveTowerOutlineHooks(),
          "mapped installed client restores and drains every tower outline hook");
    Check(!deadlock_mvm::AreTowerOutlineHooksInstalled(),
          "mapped installed client clears tower outline ownership after restoration");
    Check(deadlock_mvm::RemoveTrooperHealthbarHook(),
          "mapped installed client restores and drains every creep healthbar hook");
    Check(!deadlock_mvm::IsTrooperHealthbarHookInstalled(),
          "mapped installed client clears creep healthbar ownership after restoration");
    FreeLibrary(client);
}

void InstalledEngineAudioTargetTests() {
    std::array<wchar_t, 32768> path{};
    const auto length = GetEnvironmentVariableW(
        L"DEADLOCK_MVM_TEST_ENGINE_DLL",
        path.data(),
        static_cast<DWORD>(path.size()));
    if (length == 0)
        return;
    Check(length < path.size(),
          "installed engine audio validation path fits the fixed buffer");
    if (length >= path.size())
        return;

    const auto engine = LoadLibraryExW(
        path.data(),
        nullptr,
        DONT_RESOLVE_DLL_REFERENCES);
    Check(engine != nullptr,
          "installed engine image maps for read-only movie-audio validation");
    if (engine == nullptr)
        return;

    const auto* const base = reinterpret_cast<const std::uint8_t*>(engine);
    const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    Check(dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0,
          "installed engine has a valid DOS header");
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
        FreeLibrary(engine);
        return;
    }
    const auto* const nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
        base + dos->e_lfanew);
    Check(nt->Signature == IMAGE_NT_SIGNATURE &&
              nt->OptionalHeader.Magic == IMAGE_NT_OPTIONAL_HDR64_MAGIC,
          "installed engine has a valid PE32+ header");
    if (nt->Signature != IMAGE_NT_SIGNATURE ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
        FreeLibrary(engine);
        return;
    }

    const std::uint8_t* text = nullptr;
    std::size_t text_size = 0;
    const auto* const sections = IMAGE_FIRST_SECTION(nt);
    for (std::uint16_t index = 0;
         index < nt->FileHeader.NumberOfSections;
         ++index) {
        const auto& section = sections[index];
        if (std::memcmp(section.Name, ".text", 5) != 0)
            continue;
        const auto size = static_cast<std::size_t>(
            section.Misc.VirtualSize > section.SizeOfRawData
                ? section.Misc.VirtualSize
                : section.SizeOfRawData);
        if (section.VirtualAddress <= nt->OptionalHeader.SizeOfImage &&
            size <= nt->OptionalHeader.SizeOfImage - section.VirtualAddress) {
            text = base + section.VirtualAddress;
            text_size = size;
        }
        break;
    }
    Check(text != nullptr && text_size != 0,
          "installed engine exposes a bounded text section");
    if (text != nullptr && text_size != 0) {
        const auto pattern = deadlock_mvm::ParsePattern(
            deadlock_mvm::kEngineMovieAudioServicePattern);
        Check(pattern.has_value(),
              "movie-audio service signature parses");
        if (pattern) {
            const auto hits = deadlock_mvm::FindPattern(
                text,
                text_size,
                *pattern,
                2);
            Check(hits.size() == 1,
                  "installed engine uniquely resolves the movie-audio service");
        }
    }
    FreeLibrary(engine);
}

void LibgmaviTests() {
    const auto path = std::filesystem::temp_directory_path() /
        ("deadlockmvm-libgmavi-" + std::to_string(GetCurrentProcessId()) + ".avi");
    std::error_code ignored{};
    std::filesystem::remove(path, ignored);
    auto* writer = gmav_open(path.string().c_str(), 2, 2, 120);
    Check(writer != nullptr, "libgmavi opens a deterministic 120 FPS AVI pass");
    if (writer == nullptr)
        return;
    std::array<std::uint8_t, 16> first{
        0, 0, 255, 0, 255, 0,
        0, 0,
        255, 0, 0, 255, 255, 255,
        0, 0,
    };
    auto second = first;
    std::reverse(second.begin(), second.end());
    Check(gmav_add(writer, first.data()) && gmav_add(writer, second.data()),
          "libgmavi accepts synchronized uncompressed BGR frames");
    Check(gmav_finish(writer), "libgmavi finalizes its AVI indices and headers");

    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    Check(static_cast<bool>(stream) && stream.tellg() > 4096,
          "libgmavi produces a non-empty AVI artifact");
    if (stream) {
        stream.seekg(0, std::ios::beg);
        std::vector<std::uint8_t> bytes(
            static_cast<std::size_t>(std::filesystem::file_size(path)));
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        std::uint32_t main_frames = 0;
        std::uint32_t stream_frames = 0;
        std::uint32_t max_bytes_per_sec = 0;
        std::uint32_t suggested_buffer = 0;
        if (bytes.size() >= 0x90) {
            std::memcpy(&main_frames, bytes.data() + 0x30, sizeof(main_frames));
            std::memcpy(&stream_frames, bytes.data() + 0x8C, sizeof(stream_frames));
            std::memcpy(&max_bytes_per_sec, bytes.data() + 0x24,
                        sizeof(max_bytes_per_sec));
            std::memcpy(&suggested_buffer, bytes.data() + 0x3C,
                        sizeof(suggested_buffer));
        }
        Check(main_frames == 2 && stream_frames == 2,
              "libgmavi records both main-header and stream-header frame counts");
        // 2x2 BGR rows align to 8 bytes, so one frame is 16 bytes: the reported
        // ceiling must stay at or below 0x0FFFFFFF so consumers that multiply by
        // 8 cannot overflow (Windows would otherwise report 0 kbps).
        Check(max_bytes_per_sec == 16 * 120 &&
                  max_bytes_per_sec <= 0x0FFFFFFFu,
              "libgmavi keeps maxBytesPerSec inside the consumer-safe range");
        Check(suggested_buffer == 16,
              "libgmavi reports the aligned frame buffer size");
    }
    stream.close();
    std::filesystem::remove(path, ignored);

    const auto large_path = std::filesystem::temp_directory_path() /
        ("deadlockmvm-libgmavi-large-" + std::to_string(GetCurrentProcessId()) + ".avi");
    std::filesystem::remove(large_path, ignored);
    auto* large_writer = gmav_open(large_path.string().c_str(), 1920, 1080, 300);
    Check(large_writer != nullptr, "libgmavi opens a 1080p 300 FPS AVI pass");
    if (large_writer != nullptr) {
        std::vector<std::uint8_t> frame(1920u * 1080u * 3u, 0x7Fu);
        Check(gmav_add(large_writer, frame.data()),
              "libgmavi accepts a full-resolution frame");
        Check(gmav_finish(large_writer), "libgmavi finalizes an oversized-rate AVI");
        std::ifstream large_stream(large_path, std::ios::binary);
        std::array<std::uint8_t, 0x40> header{};
        large_stream.read(reinterpret_cast<char*>(header.data()),
                          static_cast<std::streamsize>(header.size()));
        std::uint32_t clamped_rate = 0;
        std::memcpy(&clamped_rate, header.data() + 0x24, sizeof(clamped_rate));
        Check(clamped_rate == 0x0FFFFFFFu,
              "libgmavi clamps the maxBytesPerSec overflow for consumers");
        large_stream.close();
        std::filesystem::remove(large_path, ignored);
    }
}

} // namespace

int main() {
    using namespace deadlock_mvm;
    Check(ShouldEnterCleanFootage(false, true), "F10 hides a visible editor");
    Check(!ShouldEnterCleanFootage(true, false), "F10 restores the editor from clean footage");
    Check(!ShouldEnterCleanFootage(false, false), "F10 restores the editor from Deadlock HUD mode");
    Check(!ShouldRetryCameraStartup(false, ErrorCode::client_module_missing, true, false),
          "slow startup waits without resolving an absent client");
    Check(ShouldRetryCameraStartup(false, ErrorCode::client_module_missing, true, true),
          "client arrival recovers camera startup after the initial timeout");
    Check(!ShouldRetryCameraStartup(true, ErrorCode::client_module_missing, true, true),
          "resolved camera targets are never rescanned");
    Check(!ShouldRetryCameraStartup(false, ErrorCode::client_module_missing, false, true),
          "startup recovery requires a validated host handshake");
    for (const auto error : {ErrorCode::signature_missing, ErrorCode::signature_ambiguous,
                            ErrorCode::hook_runtime_invalid, ErrorCode::protocol_error})
        Check(!ShouldRetryCameraStartup(false, error, true, true),
              "startup recovery preserves hard validation failures");
    PipeAcceptPolicyTests();
    PatternTests();
    SliderWidgetTests();
    D3D11ContextHookPolicyTests();
    InstalledClientTargetTests();
    InstalledEngineAudioTargetTests();
    ProtocolTests();
    LookSettings neutral{};
    Check(ValidateLookSettings(neutral) && IsNeutralLook(neutral), "neutral look validates and bypasses");
    neutral.enabled = 1;
    Check(IsNeutralLook(neutral), "enabled identity avoids an effect pass");
    neutral.exposure = 1;
    Check(!IsNeutralLook(neutral), "exposure requires processing");
    neutral.exposure = std::numeric_limits<float>::quiet_NaN();
    Check(!ValidateLookSettings(neutral), "NaN look rejected");
    neutral = LookSettings{}; neutral.lut_size = 34;
    Check(!ValidateLookSettings(neutral), "oversized LUT rejected");
    neutral = LookSettings{}; neutral.bloom_quality = 3;
    Check(!ValidateLookSettings(neutral), "unknown quality rejected");
    neutral = LookSettings{}; neutral.gamma_r = 0;
    Check(!ValidateLookSettings(neutral), "zero gamma rejected");
    Check(offsetof(SmvmSnapshotPayload, look) == 1128 && sizeof(LookSettings) == 140, "look wire offset and size");
    Check(ValidatePayloadSize(MessageType::set_look_lut, 16 + 33 * 33 * 33 * 12), "bounded 33 cube accepted");

    LibgmaviTests();
    if (failures == 0)
        std::cout << "DeadlockMVM.Native.Tests PASS\n";
    return failures == 0 ? 0 : 1;
}

#include "debug_settings_xml.hpp"

namespace pfe {
namespace {

// Stock PlayStation 5 13.60 Debug Settings root manifest with the
// id_fileexplorer entry added. All stock elements and attributes are kept.
constexpr char kDebugSettingsXml[] = R"DBGXML(<?xml version="1.0" encoding="UTF-8" ?>

<system_settings version="1.0" plugin="debug_settings_plugin">

  <!-- ★Debug Settings -->
  <setting_list id="id_debug_settings" title="★Debug Settings">

    <!-- Game -->
    <link id="id_game" title="Game" file="DebugSettings/data/debug_settings_game.xml" />

    <!-- System -->
    <link id="id_system" title="System" file="DebugSettings/data/debug_settings_system.xml" />

    <!-- Multi User -->
    <link id="id_multi_user" title="Multi User" file="DebugSettings/data/debug_settings_multi_user.xml" />

    <!-- PlayStation Network -->
    <link id="id_np" title="PlayStation Network" file="DebugSettings/data/debug_settings_psn.xml" />

    <!-- PSN Sandbox -->
    <button id="id_psnsb" title="msgid_sandbox_1" />

    <!-- Accelerated Test -->
    <link id="id_at" title="Accelerated Test" file="DebugSettings/data/debug_settings_at.xml" />

    <!-- Accessibility -->
    <link id="id_accessibility" title="Accessibility" file="DebugSettings/data/debug_settings_accessibility.xml" />

    <!-- Activation -->
    <link id="id_activation" title="Activation" file="DebugSettings/data/debug_settings_activation.xml" />

    <!-- Auto Test -->
    <link id="id_autotest" title="Auto Test" file="DebugSettings/data/debug_settings_auto_test.xml" />

    <!-- AV Content Management -->
    <link id="id_av_content" title="AV Content Management" file="DebugSettings/data/debug_settings_av_content.xml" />

    <!-- Bg Daily Check -->
    <link id="id_dailycheck" title="Bg Daily Check" file="DebugSettings/data/debug_settings_dailycheck.xml" />

    <!-- BGS -->
    <link id="id_bgs" title="BGS" file="DebugSettings/data/debug_settings_bgs.xml" />

    <!-- Boot Parameters -->
    <link id="id_bp" title="Boot Parameters" file="DebugSettings/data/debug_settings_boot_param.xml" />

    <!-- Common Dialog -->
    <link id="id_cmndialog" title="Common Dialog" file="DebugSettings/data/debug_settings_cmndialog.xml" />

    <!-- Console Feature Flag -->
    <link id="id_cff" title="Console Feature Flag" file="DebugSettings/data/debug_settings_cff.xml" />

    <!-- Controller Setting -->
    <link id="id_controller" title="Controller Setting" file="DebugSettings/data/debug_settings_controller.xml" />

    <!-- Core Dump -->
    <link id="id_coredump" title="Core Dump" file="DebugSettings/data/debug_settings_core_dump.xml" />

    <!-- Crash Reporting -->
    <link id="id_crashreport" title="Crash Reporting" file="DebugSettings/data/debug_settings_crash_report.xml" />

    <!-- Cronos -->
    <link id="id_cronos" title="Cronos" file="DebugSettings/data/debug_settings_cronos.xml" />

    <!-- Database -->
    <link id="id_database" title="Database" file="DebugSettings/data/debug_settings_database.xml" />

    <!-- Date and Time -->
    <link id="id_datetime" title="Date and Time" file="DebugSettings/data/debug_settings_date_time.xml" />

    <!-- Detachable Disc Drive -->
    <link id="id_ddd" title="Detachable Disc Drive" file="DebugSettings/data/debug_settings_ddd.xml" />

    <!-- External HDD -->
    <link id="id_external_hdd" title="External HDD" file="DebugSettings/data/debug_settings_external_hdd.xml" />

    <!-- Game Live Streaming -->
    <link id="id_gls" title="Game Live Streaming" file="DebugSettings/data/debug_settings_gls.xml" />

    <!-- Graphics -->
    <link id="id_graphics" title="Graphics" file="DebugSettings/data/debug_settings_graphics.xml" />

    <!-- Hardware -->
    <link id="id_hardware" title="Hardware" file="DebugSettings/data/debug_settings_hardware.xml" />

    <!-- HID Config Service -->
    <link id="id_hid_config" title="HID Config Service" file="DebugSettings/data/debug_settings_hid_config.xml" />

    <!-- License Activation -->
    <link id="id_licenseactivation" title="License Activation" file="DebugSettings/data/debug_settings_licenseactivation.xml" />

    <!-- LnC -->
    <link id="id_lnc" title="LnC" file="DebugSettings/data/debug_settings_lnc.xml" />

    <!-- M.2 SSD -->
    <link id="id_m2_ssd" title="M.2 SSD" file="DebugSettings/data/debug_settings_m2_ssd.xml" />

    <!-- MCS Setting -->
    <link id="id_mcs" title="MCS Setting" file="DebugSettings/data/debug_settings_mcs.xml" />

    <!-- Media SDK -->
    <link id="id_media_sdk" title="Media SDK" file="DebugSettings/data/debug_settings_media_sdk.xml" />

    <!-- Memory -->
    <link id="id_memory" title="Memory" file="DebugSettings/data/debug_settings_memory.xml" />

    <!-- Network -->
    <link id="id_network" title="Network" file="DebugSettings/data/debug_settings_network.xml" />

    <!-- Network (DEV) -->
    <link id="id_network_dev" title="Network (DEV)" file="DebugSettings/data/debug_settings_network_dev.xml" />

    <!-- Party -->
    <link id="id_party" title="Party" file="DebugSettings/data/debug_settings_party.xml" />

    <!-- PlayStation VR -->
    <link id="id_morpheus" title="PlayStation VR" file="DebugSettings/data/debug_settings_morpheus.xml" />

    <!-- PlayStation VR2 -->
    <link id="id_next_gen_vr" title="PlayStation VR2" file="DebugSettings/data/debug_settings_next_gen_vr.xml" />

    <!-- Power Save Settings -->
    <link id="id_powersave" title="Power Save Settings" file="DebugSettings/data/debug_settings_power_save.xml" />

    <!-- PS4 Games/Applications -->
    <link id="id_ps4_bc" title="PS4 Games/Applications" file="DebugSettings/data/debug_settings_ps4_bc.xml"/>

    <!-- PSCloud Application -->
    <link id="id_pscloud" title="PSCloud Application" file="DebugSettings/data/debug_settings_pscloud.xml" />

    <!-- PSW Settings -->
    <link id="id_psw" title="PSW Settings" file="DebugSettings/data/debug_settings_psw.xml" />

    <!-- QAF -->
    <link id="id_qaf" title="QAF" file="DebugSettings/data/debug_settings_qaf.xml" />

    <!-- Remote Play -->
    <link id="id_remoteplay" title="Remote Play" file="DebugSettings/data/debug_settings_remoteplay.xml" />

    <!-- RNPS -->
    <link id="id_rnps" title="RNPS" file="DebugSettings/data/debug_settings_rnps.xml" />

    <!-- ScreenShot Settings -->
    <link id="id_screenshot" title="ScreenShot Settings" file="DebugSettings/data/debug_settings_screenshot.xml" />

    <!-- Share -->
    <link id="id_share" title="Share" file="DebugSettings/data/debug_settings_share.xml" />

    <!-- Share Play -->
    <link id="id_shareplay" title="Share Play" file="DebugSettings/data/debug_settings_share_play.xml" />

    <!-- Sound and Screen -->
    <link id="id_soundscreen" title="Sound and Screen" file="DebugSettings/data/debug_settings_sound_screen.xml" />

    <!-- STT/TTS -->
    <link id="id_stt_tts" title="STT/TTS" file="DebugSettings/data/debug_settings_stt_tts.xml" />

    <!-- System Logger -->
    <link id="id_logger" title="System Logger" file="DebugSettings/data/debug_settings_system_logger.xml" />

    <!-- System Update -->
    <link id="id_update" title="System Update" file="DebugSettings/data/debug_settings_update.xml" />

    <!-- Unified Telemetry -->
    <link id="id_unified_telemetry" title="Unified Telemetry" file="DebugSettings/data/debug_settings_unified_telemetry.xml" />

    <!-- Web -->
    <link id="id_web" title="Web" file="DebugSettings/data/debug_settings_web.xml" />

    <!-- Workaround Controller -->
    <link id="id_workaround" title="Workaround Controller" file="DebugSettings/data/debug_settings_workaround.xml" />

    <!-- PS5FileExplorer -->
    <link id="id_fileexplorer" title="File Explorer" file="DebugSettings/data/fileexplorer.xml" />

  </setting_list>

</system_settings>)DBGXML";

} // namespace

std::string debug_settings_modified_xml() {
  return std::string(kDebugSettingsXml);
}

} // namespace pfe

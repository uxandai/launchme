#pragma once
// Ustawienia → System → Kopia i przenoszenie in Launcher (src/app/transfer.cpp, src/app/transfer_lan.cpp):
// export, a backup's import, direct LAN transfer, Playnite's import, and the one job running in the background.
#include "../library/foreign_games.hpp"
#include "../library/playnite_import.hpp"
#include "../net/lan_transfer.hpp"
#include "../net/lan_transfer_crypto.hpp"
#include "../platform/profile_transfer.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace launcher_state {
struct TransferState {
    enum class Job { none, measuring, exporting, staging, reading_playnite, lan_receiving, lan_sending };
    Job job = Job::none;
    uint64_t done = 0, total = 0;               // The job's bytes so far (exporting, staging, LAN).
    std::shared_ptr<std::atomic_bool> cancel;   // Anuluj: the job stops at its next file/poll.
    uint32_t generation = 0;
    std::wstring status;                        // The last job's result line ("Kopia gotowa: …", an error).
    bool status_error = false;
    bool restart_ready = false;                 // An import is staged: Uruchom ponownie.

    // Export.
    std::set<profile_transfer::Part> export_parts{profile_transfer::Part::settings, profile_transfer::Part::library,
                                                  profile_transfer::Part::artwork};
    std::map<profile_transfer::Part, profile_transfer::PartSize> sizes;
    std::wstring password;                      // Typed once per session; sealed parts need it.

    // A picked backup (or a received LAN transfer).
    std::filesystem::path zip;
    std::optional<profile_transfer::Manifest> manifest;
    std::set<profile_transfer::Part> import_parts;
    profile_transfer::Mode mode = profile_transfer::Mode::merge;
    std::wstring paths;                         // "D:\ROMs => /mnt/roms; …"

    // Direct LAN transfer (src/app/transfer_lan.cpp).
    std::set<profile_transfer::Part> lan_parts{profile_transfer::Part::settings, profile_transfer::Part::keys};
    std::wstring lan_target;                    // Receiver's private LAN IPv4 (e.g. 192.168.1.42).
    std::wstring lan_pin;                       // 6-digit PIN typed by the sender.
    std::wstring lan_peer;                      // Remote device name reported by handshake.
    std::wstring lan_receive_ip;
    std::vector<std::wstring> lan_receive_extra_ips;
    uint16_t lan_receive_port = 0;
    std::wstring lan_receive_pin;
    int lan_receive_seconds = 0;
    int lan_receive_attempts = lan_transfer::max_pin_attempts;
    lan_transfer::ReceiveProgress::Phase lan_receive_phase = lan_transfer::ReceiveProgress::Phase::listening;
    lan_transfer::SendProgress::Phase lan_send_phase = lan_transfer::SendProgress::Phase::connecting;
    std::filesystem::path lan_temp_zip;         // Temp ZIP received over LAN; removed after staging or discard.
    std::string lan_secret;                     // Handshake-derived ZIP password; wiped after use.
    std::function<lan_transfer::ReceiveResult(const lan_transfer::ReceiveRequest&)> lan_receive_fn = lan_transfer::receive;
    std::function<lan_transfer::SendResult(const lan_transfer::SendRequest&)> lan_send_fn = lan_transfer::send;

    // Playnite.
    std::filesystem::path playnite_source;
    std::shared_ptr<const playnite::Library> playnite;
    playnite::Options playnite_options;

    // Games added by hand to Heroic, Lutris or Bottles; nullopt: not looked for yet.
    std::optional<std::vector<foreign_games::Found>> foreign;
    bool foreign_looking = false;
    std::function<std::vector<foreign_games::Found>()> foreign_scan = foreign_games::scan; // Replaced by the UI tests.

    ~TransferState() { lan_transfer::crypto::wipe(lan_secret); }
};
} // namespace launcher_state

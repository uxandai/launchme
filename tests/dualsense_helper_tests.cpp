// Portable checks of the Linux helper's decisions. No device, service or elevated process.
#include "helper_logic.h"
#include <string_view>

int main() {
    using namespace std::literals;
    const char* names[] = {"0005:054C:0CE6.0001", "0005:054c:0df2.00Af", "0003:054C:0CE6.0002", "../input/event0"};
    if (!helper_valid_hid_name(names[0]) || !helper_valid_hid_name(names[1])) return 1;
    if (helper_valid_hid_name(names[2]) || helper_valid_hid_name(names[3]) ||
        helper_valid_hid_name("0005:054C:0CE6.00*\n") || helper_valid_hid_name(nullptr)) return 2;
    char rules[1024]{};
    if (helper_hide_rules(names, 4, rules, sizeof rules) <= 0) return 3;
    const std::string_view text(rules);
    if (text.find(names[0]) == text.npos || text.find(names[1]) == text.npos ||
        text.find(names[2]) != text.npos || text.find(names[3]) != text.npos ||
        text.find("TAG-=\"uaccess\"") == text.npos || helper_hide_rules(names, 4, rules, 30) != -1) return 4;
    const char* ports = "hub port sta spd dev\nhs 0000 006 003\nss 0008 004 000\nhs 0001 004 000\n";
    if (helper_free_vhci_port(ports) != 1 || !helper_vhci_port_used(ports, 0) ||
        helper_vhci_port_used(ports, 1) || helper_vhci_port_used(ports, 99)) return 5;
    if (helper_free_vhci_port("000 005\n003 004") != 3 || helper_free_vhci_port("ss 001 004\nhs 002 006") != -1) return 6;
    if (helper_config_uid("# comment\nuid=1000\n") != 1000 || helper_config_uid("uid=0") != -1 ||
        helper_config_uid("uid=12x") != -1 || helper_config_uid("uid=999999999999999999999") != -1) return 7;
    char line[] = "hide 0005:054C:0CE6.0001\r\n";
    char* arg = nullptr;
    if (helper_split_request(line, &arg) != "hide"sv || std::string_view(arg) != names[0]) return 8;
    char attach[] = "attach\n";
    if (helper_split_request(attach, &arg) != "attach"sv || *arg) return 9;
    return 0;
}

#include "config_manager.h"
#include "encoding_utils.h"
#include "nlohmann/json.hpp"

#include <windows.h>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <algorithm>
#include <string>
#include <vector>

namespace {

int g_pass = 0;
int g_fail = 0;

#define TEST_CHECK(cond, name) \
    do { \
        if (cond) { \
            std::cout << "[PASS] " << (name) << std::endl; \
            ++g_pass; \
        } else { \
            std::cout << "[FAIL] " << (name) << " (line " << __LINE__ << ")" << std::endl; \
            ++g_fail; \
        } \
    } while (0)

std::filesystem::path resolve_repo_root() {
#ifdef QUICKDNS_SOURCE_DIR
    {
        std::filesystem::path p(QuickDns::Encoding::utf8_to_wide(QUICKDNS_SOURCE_DIR));
        if (std::filesystem::exists(p / L"CMakeLists.txt")) {
            return p;
        }
    }
#endif
    std::error_code ec;
    std::filesystem::path cwd = std::filesystem::current_path(ec);
    if (!ec) {
        if (std::filesystem::exists(cwd / L"CMakeLists.txt")) {
            return cwd;
        }
        if (cwd.has_parent_path() && std::filesystem::exists(cwd.parent_path() / L"CMakeLists.txt")) {
            return cwd.parent_path();
        }
    }
    return cwd;
}

bool pool_contains(const std::vector<std::string>& pool, const std::string& ip) {
    return std::find(pool.begin(), pool.end(), ip) != pool.end();
}

} // namespace

int main() {
    _putenv_s("TESTING", "1");
    std::cout << "=== QuickDNS: Test Config Manager ===" << std::endl;

    std::error_code ec;
    const std::filesystem::path tempDir =
        std::filesystem::temp_directory_path(ec) /
        (L"quickdns_test_config_" + std::to_wstring(GetCurrentProcessId()));
    // 7. ui_style JSON round-trip and invalid value sanitization on load
    {
        const std::filesystem::path stylePath = tempDir / L"ui_style_test.json";
        {
            ConfigManager cfgStyle(stylePath);
            TEST_CHECK(cfgStyle.get_ui_style() == "graphite", "Fresh config defaults ui_style to 'graphite'");
            cfgStyle.set_ui_style("liquid_glass");
            TEST_CHECK(cfgStyle.save_to_file(), "Saved config with ui_style='liquid_glass'");
        }
        {
            ConfigManager cfgStyleReload(stylePath);
            TEST_CHECK(cfgStyleReload.get_ui_style() == "liquid_glass",
                       "Reloaded config preserved ui_style='liquid_glass'");
            cfgStyleReload.set_ui_style("graphite");
            TEST_CHECK(cfgStyleReload.save_to_file(), "Saved config switched back to ui_style='graphite'");
        }
        {
            ConfigManager cfgStyleBack(stylePath);
            TEST_CHECK(cfgStyleBack.get_ui_style() == "graphite",
                       "Reloaded config preserved ui_style='graphite'");
        }

        // Inject invalid ui_style directly on disk and verify safe fallback to 'graphite'
        {
            std::ifstream in(stylePath, std::ios::in | std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            nlohmann::json root = nlohmann::json::parse(raw);
            root["ui_style"] = "invalid_glass_theme";
            std::ofstream out(stylePath, std::ios::out | std::ios::binary | std::ios::trunc);
            out << root.dump(2);
        }
        {
            ConfigManager cfgSanitized(stylePath);
            TEST_CHECK(cfgSanitized.get_ui_style() == "graphite",
                       "Invalid on-disk ui_style safely falls back to 'graphite'");
        }
    }

    std::filesystem::remove_all(tempDir, ec);
    std::filesystem::create_directories(tempDir, ec);
    TEST_CHECK(std::filesystem::exists(tempDir), "Created isolated per-PID temp directory");

    {
        const auto path = tempDir / L"notifications.json";
        ConfigManager initial(path);
        TEST_CHECK(initial.get_icon_mode() == "dark", "Default icon is dark");
        for (auto mode : {"dark", "light"}) {
            initial.set_icon_mode(mode);
            TEST_CHECK(initial.save_to_file() && ConfigManager(path).get_icon_mode() == mode,
                       "Icon selection survives restart");
        }
        nlohmann::json legacy;
        std::ifstream(path) >> legacy;
        legacy["icon_mode"] = "auto";
        legacy["theme"] = "light";
        std::ofstream(path) << legacy;
        ConfigManager migrated(path);
        TEST_CHECK(migrated.get_icon_mode() == "light", "Keep current icon when retiring auto mode");
        migrated.set_theme_mode("dark");
        migrated.set_ui_style("liquid_glass");
        TEST_CHECK(migrated.save_to_file() && ConfigManager(path).get_icon_mode() == "light",
                   "Changing theme and style leaves the icon untouched");
        initial.set_icon_mode("invalid");
        TEST_CHECK(initial.get_icon_mode() == "dark", "Invalid icon preference defaults to dark");
        TEST_CHECK(initial.notifications_enabled(), "Notifications enabled by default");
        initial.set_notifications_enabled(false);
        TEST_CHECK(!initial.notifications_enabled() && initial.save_to_file(), "Mute notifications immediately and save");
        ConfigManager muted(path);
        TEST_CHECK(!muted.notifications_enabled(), "Notifications stay muted on restart");
        muted.set_theme_mode("light");
        TEST_CHECK(muted.save_to_file() && !ConfigManager(path).notifications_enabled(),
                   "Other preferences preserve mute");
        muted.set_notifications_enabled(true);
        TEST_CHECK(muted.save_to_file() && ConfigManager(path).notifications_enabled(), "Re-enable notifications");

        nlohmann::json root;
        std::ifstream(path) >> root;
        root.erase("notifications_enabled");
        std::ofstream(path) << root;
        TEST_CHECK(ConfigManager(path).notifications_enabled(), "Older profiles keep notifications enabled");
        root["notifications_enabled"] = "invalid";
        std::ofstream(path) << root;
        ConfigManager recovered(path);
        TEST_CHECK(recovered.notifications_enabled() && recovered.get_theme_mode() == "light",
                   "Invalid notification setting leaves other preferences intact");
    }

    const std::filesystem::path repoRoot = resolve_repo_root();
    const std::filesystem::path testPath = tempDir / L"profiles_main.json";

    // 1. Creation, default presets, custom profile add, duplicate/empty ID rejection
    {
        ConfigManager cfg(testPath);
        auto profiles = cfg.get_all_profiles();
        TEST_CHECK(profiles.size() == 17, "Default profiles count is 17");
        TEST_CHECK(cfg.get_theme_mode() == "dark", "Default theme mode is 'dark'");
        TEST_CHECK(cfg.get_active_profile_id() == "dhcp", "Default active profile ID is 'dhcp'");

        for (const char* retiredId : {"comss", "malw", "astracat", "mafioznik", "shecan", "controld", "akile"}) {
            TEST_CHECK(!cfg.get_profile_by_id(retiredId).has_value(),
                       std::string("Retired built-in preset absent: ") + retiredId);
        }

        auto pereval = cfg.get_profile_by_id("pereval");
        TEST_CHECK(pereval.has_value() &&
                   pereval->primary_ipv4 == "153.80.200.170" &&
                   pereval->secondary_ipv4.empty() &&
                   pereval->doh_template == "https://free.pereval.top/dns-query" &&
                   pereval->website_url == "https://pereval.top/" &&
                   pereval->is_smart_dns && pereval->is_builtin && !pereval->is_dhcp &&
                   pereval->ip_pool.size() == 1 &&
                   pool_contains(pereval->ip_pool, "153.80.200.170"),
                   "Preset 'pereval' verified");

        auto wlrus = cfg.get_profile_by_id("wlrus");
        TEST_CHECK(wlrus.has_value() &&
                   wlrus->primary_ipv4 == "95.85.240.254" &&
                   wlrus->secondary_ipv4 == "138.124.254.134" &&
                   wlrus->doh_template == "https://dns.wlrus.cfd/dns-query" &&
                   wlrus->website_url == "https://site.dns.wlrus.cfd/" &&
                   wlrus->is_smart_dns && wlrus->is_builtin && !wlrus->is_dhcp &&
                   wlrus->ip_pool.size() == 2,
                   "Preset 'wlrus' verified");

        auto webshift = cfg.get_profile_by_id("webshift");
        TEST_CHECK(webshift.has_value() &&
                   webshift->primary_ipv4 == "31.31.207.68" &&
                   webshift->secondary_ipv4.empty() &&
                   webshift->doh_template == "https://dns.webshiftvpn.ru/dns-query" &&
                   webshift->website_url == "https://dns.webshiftvpn.ru/" &&
                   webshift->is_smart_dns && webshift->is_builtin && !webshift->is_dhcp &&
                   webshift->ip_pool.size() == 1,
                   "Preset 'webshift' verified");

        auto geohide = cfg.get_profile_by_id("geohide");
        TEST_CHECK(geohide.has_value() &&
                   geohide->primary_ipv4 == "143.20.64.192" &&
                   geohide->secondary_ipv4 == "37.221.93.128" &&
                   geohide->doh_template == "https://dns.geohide.ru/dns-query" &&
                   geohide->website_url == "https://github.com/Internet-Helper/GeoHideDNS" &&
                   geohide->is_smart_dns && geohide->ip_pool.size() == 6,
                   "Preset 'geohide' verified");

        auto geohide_eu = cfg.get_profile_by_id("geohide_eu");
        TEST_CHECK(geohide_eu.has_value() &&
                   geohide_eu->primary_ipv4 == "37.221.93.128" &&
                   geohide_eu->secondary_ipv4 == "45.131.64.204" &&
                   geohide_eu->doh_template == "https://eu.geohide.ru/dns-query" &&
                   geohide_eu->is_smart_dns && geohide_eu->ip_pool.size() == 6,
                   "Preset 'geohide_eu' verified");

        auto geohide_us = cfg.get_profile_by_id("geohide_us");
        TEST_CHECK(geohide_us.has_value() &&
                   geohide_us->primary_ipv4 == "192.255.159.240" &&
                   geohide_us->secondary_ipv4 == "107.175.76.134" &&
                   geohide_us->doh_template == "https://us.geohide.ru/dns-query" &&
                   geohide_us->is_smart_dns && geohide_us->ip_pool.size() == 4,
                   "Preset 'geohide_us' verified");

        auto bezmezhau = cfg.get_profile_by_id("bezmezhau");
        TEST_CHECK(bezmezhau.has_value() &&
                   bezmezhau->primary_ipv4 == "143.20.64.55" &&
                   bezmezhau->secondary_ipv4 == "31.58.216.201" &&
                   bezmezhau->doh_template == "https://dns.bezmezhau.com/dns-query" &&
                   bezmezhau->ip_pool.size() == 3 &&
                   !pool_contains(bezmezhau->ip_pool, "185.236.10.189"),
                   "Preset 'bezmezhau' verified");

        auto bezmezhau_ru = cfg.get_profile_by_id("bezmezhau_ru");
        TEST_CHECK(bezmezhau_ru.has_value() &&
                   bezmezhau_ru->primary_ipv4 == "178.18.158.197" &&
                   bezmezhau_ru->secondary_ipv4 == "185.236.10.189" &&
                   bezmezhau_ru->doh_template == "https://sync.bezmezhau.com/dns-query" &&
                   bezmezhau_ru->is_smart_dns && bezmezhau_ru->is_builtin &&
                   bezmezhau_ru->ip_pool.size() == 2 &&
                   !pool_contains(bezmezhau_ru->ip_pool, "143.20.64.55") &&
                   !pool_contains(bezmezhau_ru->ip_pool, "31.58.216.201"),
                   "Preset 'bezmezhau_ru' verified");

        auto magicdns = cfg.get_profile_by_id("magicdns");
        TEST_CHECK(magicdns.has_value() &&
                   magicdns->name == "MagicDNS (DoH)" &&
                   magicdns->primary_ipv4 == "109.120.187.249" &&
                   magicdns->secondary_ipv4 == "217.144.190.216" &&
                   magicdns->doh_template == "https://dns.magicdns.ru/dns-query" &&
                   magicdns->website_url == "https://magicdns.ru/" &&
                   magicdns->is_smart_dns && magicdns->is_builtin &&
                   magicdns->ip_pool.size() == 2,
                   "Preset 'magicdns' verified");

        auto lunemi = cfg.get_profile_by_id("lunemi");
        TEST_CHECK(lunemi.has_value() &&
                   lunemi->name == "Lunemi DNS (DoH)" &&
                   lunemi->primary_ipv4 == "2.26.229.27" &&
                   lunemi->secondary_ipv4.empty() &&
                   lunemi->doh_template == "https://lunemi.ru/dns-query" &&
                   lunemi->website_url == "https://dns.dagami.ru/" &&
                   lunemi->is_smart_dns && lunemi->is_builtin &&
                   lunemi->ip_pool.size() == 1,
                   "Preset 'lunemi' verified");

        auto dns_ai = cfg.get_profile_by_id("dns_ai");
        TEST_CHECK(dns_ai.has_value() &&
                   dns_ai->name == "DNS-AI (DoH)" &&
                   dns_ai->primary_ipv4 == "104.21.82.125" &&
                   dns_ai->secondary_ipv4 == "172.67.157.232" &&
                   dns_ai->primary_ipv6 == "2606:4700:3035::6815:527d" &&
                   dns_ai->secondary_ipv6 == "2606:4700:3030::ac43:9de8" &&
                   dns_ai->doh_template == "https://cf.dns-ai.ru/dns-query" &&
                   dns_ai->website_url == "https://dns-ai.ru/" &&
                   dns_ai->is_builtin && !dns_ai->is_dhcp && dns_ai->is_smart_dns &&
                   dns_ai->ip_pool.size() == 2 &&
                   pool_contains(dns_ai->ip_pool, "104.21.82.125") &&
                   pool_contains(dns_ai->ip_pool, "172.67.157.232"),
                   "Preset 'dns_ai' (DNS-AI DoH) verified");

        auto zapret = cfg.get_profile_by_id("zapret");
        TEST_CHECK(zapret.has_value() &&
                   zapret->name == "Zapret DNS (DoH)" &&
                   zapret->primary_ipv4 == "188.114.96.11" &&
                   zapret->secondary_ipv4 == "188.114.97.11" &&
                   zapret->primary_ipv6 == "2a06:98c1:3120::b" &&
                   zapret->secondary_ipv6 == "2a06:98c1:3121::b" &&
                   zapret->doh_template == "https://dns.zapret.moe/dns-query" &&
                   zapret->website_url.empty() &&
                   zapret->is_smart_dns && zapret->is_builtin &&
                   zapret->ip_pool.size() == 2,
                   "Preset 'zapret' (Zapret DoH) verified");

        auto cloudflare = cfg.get_profile_by_id("cloudflare");
        TEST_CHECK(cloudflare.has_value() && !cloudflare->is_smart_dns && cloudflare->is_builtin,
                   "Preset 'cloudflare' verified");

        auto google = cfg.get_profile_by_id("google");
        TEST_CHECK(google.has_value() && !google->is_smart_dns && google->is_builtin,
                   "Preset 'google' verified");

        auto quad9 = cfg.get_profile_by_id("quad9");
        TEST_CHECK(quad9.has_value() && !quad9->is_smart_dns && quad9->is_builtin,
                   "Preset 'quad9' verified");

        auto adguard = cfg.get_profile_by_id("adguard");
        TEST_CHECK(adguard.has_value() && !adguard->is_smart_dns && adguard->is_builtin,
                   "Preset 'adguard' verified");

        auto dhcp = cfg.get_profile_by_id("dhcp");
        TEST_CHECK(dhcp.has_value() && dhcp->is_dhcp && !dhcp->is_smart_dns && dhcp->is_builtin,
                   "Preset 'dhcp' verified");

        // Reject empty ID
        DnsProfile emptyId;
        emptyId.id = "";
        emptyId.name = "Invalid Empty ID";
        emptyId.primary_ipv4 = "8.8.8.8";
        bool addedEmpty = cfg.add_profile(emptyId);
        TEST_CHECK(!addedEmpty, "add_profile rejects empty profile ID");

        // Reject duplicate built-in ID
        DnsProfile dupBuiltin;
        dupBuiltin.id = "pereval";
        dupBuiltin.name = "Duplicate Pereval";
        dupBuiltin.primary_ipv4 = "1.2.3.4";
        bool addedDupBuiltin = cfg.add_profile(dupBuiltin);
        TEST_CHECK(!addedDupBuiltin, "add_profile rejects duplicate built-in ID");

        // Add valid custom profile
        DnsProfile custom;
        custom.id = "my_custom";
        custom.name = "My Custom DNS";
        custom.description = "Test custom DNS server";
        custom.primary_ipv4 = "77.88.8.8";
        custom.secondary_ipv4 = "77.88.8.1";
        custom.doh_template = "https://dns.yandex.ru/dns-query";
        custom.is_builtin = false;
        custom.is_dhcp = false;
        custom.is_smart_dns = true;
        custom.ip_pool = {"77.88.8.8", "77.88.8.1", "77.88.8.88"};

        bool addedCustom = cfg.add_profile(custom);
        TEST_CHECK(addedCustom, "add_profile accepts valid custom profile");

        // Reject duplicate custom ID
        bool addedDupCustom = cfg.add_profile(custom);
        TEST_CHECK(!addedDupCustom, "add_profile rejects duplicate custom ID");

        auto fetchedCustom = cfg.get_profile_by_id("my_custom");
        TEST_CHECK(fetchedCustom.has_value() && fetchedCustom->is_smart_dns,
                   "Custom profile retrievable with is_smart_dns == true");

        // Theme mode & UI style persistence & normalization
        TEST_CHECK(cfg.get_ui_style() == "graphite", "Default ui_style is 'graphite'");
        cfg.set_theme_mode("light");
        TEST_CHECK(cfg.get_theme_mode() == "light", "set_theme_mode('light') sets light theme");
        cfg.set_ui_style("liquid_glass");
        TEST_CHECK(cfg.get_ui_style() == "liquid_glass", "set_ui_style('liquid_glass') sets liquid_glass style");

        cfg.set_active_profile_id("my_custom");
        bool saved = cfg.save_to_file();
        TEST_CHECK(saved, "save_to_file writes configuration to disk");
    }

    // 2. Reload from disk, update_profile (ip_pool sync), doh_template sanitization, delete_profile
    {
        ConfigManager cfgReloaded(testPath);
        TEST_CHECK(cfgReloaded.get_active_profile_id() == "my_custom", "Reloaded active_profile_id is 'my_custom'");
        TEST_CHECK(cfgReloaded.get_theme_mode() == "light", "Reloaded theme mode persisted as 'light'");
        TEST_CHECK(cfgReloaded.get_ui_style() == "liquid_glass", "Reloaded ui_style persisted as 'liquid_glass'");

        cfgReloaded.set_theme_mode("unexpected_theme_value");
        TEST_CHECK(cfgReloaded.get_theme_mode() == "dark", "Invalid theme string normalizes to 'dark'");
        cfgReloaded.set_ui_style("unknown_style_value");
        TEST_CHECK(cfgReloaded.get_ui_style() == "graphite", "Invalid ui_style string normalizes to 'graphite'");

        auto custom = cfgReloaded.get_profile_by_id("my_custom");
        TEST_CHECK(custom.has_value(), "Custom profile reloaded from disk");
        if (custom) {
            TEST_CHECK(custom->primary_ipv4 == "77.88.8.8", "Reloaded custom primary_ipv4 matches");
            TEST_CHECK(custom->is_smart_dns, "Reloaded custom is_smart_dns matches");
            TEST_CHECK(custom->ip_pool.size() == 3 && pool_contains(custom->ip_pool, "77.88.8.88"),
                       "Reloaded custom ip_pool persisted");

            // Test update_profile ip_pool auto-sync & invalid doh_template sanitization
            DnsProfile modified = *custom;
            modified.primary_ipv4 = "9.9.9.10";
            modified.secondary_ipv4 = "149.112.112.10";
            modified.doh_template = "http://insecure.example.com/dns-query"; // non-HTTPS must be sanitized
            bool updated = cfgReloaded.update_profile(modified);
            TEST_CHECK(updated, "update_profile succeeds for existing custom profile");

            auto afterUpdate = cfgReloaded.get_profile_by_id("my_custom");
            TEST_CHECK(afterUpdate.has_value(), "Updated profile exists in memory");
            if (afterUpdate) {
                TEST_CHECK(afterUpdate->primary_ipv4 == "9.9.9.10" &&
                           afterUpdate->secondary_ipv4 == "149.112.112.10",
                           "update_profile updated primary and secondary IPv4");
                TEST_CHECK(pool_contains(afterUpdate->ip_pool, "9.9.9.10") &&
                           pool_contains(afterUpdate->ip_pool, "149.112.112.10"),
                           "update_profile auto-synced new primary and secondary IPv4 into ip_pool");
                TEST_CHECK(afterUpdate->doh_template.empty(),
                           "update_profile sanitized invalid http:// doh_template to empty string");
            }
        }

        // Non-existent update_profile must return false
        DnsProfile ghost;
        ghost.id = "does_not_exist";
        ghost.name = "Ghost";
        ghost.primary_ipv4 = "1.1.1.1";
        bool updatedGhost = cfgReloaded.update_profile(ghost);
        TEST_CHECK(!updatedGhost, "update_profile returns false for unknown profile ID");

        // Invalid doh_template in add_profile must be sanitized
        DnsProfile badDoh;
        badDoh.id = "bad_doh_custom";
        badDoh.name = "Bad DoH Test";
        badDoh.primary_ipv4 = "8.8.4.4";
        badDoh.doh_template = "https://evil.example/dns-query\" ; calc";
        bool addedBadDoh = cfgReloaded.add_profile(badDoh);
        TEST_CHECK(addedBadDoh, "add_profile accepts profile while sanitizing bad doh_template");
        auto fetchedBadDoh = cfgReloaded.get_profile_by_id("bad_doh_custom");
        TEST_CHECK(fetchedBadDoh.has_value() && fetchedBadDoh->doh_template.empty() &&
                   pool_contains(fetchedBadDoh->ip_pool, "8.8.4.4"),
                   "add_profile cleared injection doh_template and synced primary_ipv4 into ip_pool");

        // Delete active custom profile -> active_profile_id falls back to dhcp
        bool deletedCustom = cfgReloaded.delete_profile("my_custom");
        TEST_CHECK(deletedCustom, "delete_profile removes custom profile");
        TEST_CHECK(!cfgReloaded.get_profile_by_id("my_custom").has_value(), "Deleted profile no longer present");
        TEST_CHECK(cfgReloaded.get_active_profile_id() == "dhcp",
                   "Deleting active custom profile resets active_profile_id to 'dhcp'");

        // Built-in profiles cannot be deleted
        bool deletedPereval = cfgReloaded.delete_profile("pereval");
        bool deletedDhcp = cfgReloaded.delete_profile("dhcp");
        TEST_CHECK(!deletedPereval && !deletedDhcp, "Built-in profiles cannot be deleted");
    }

    // 3. Round-trip verification: quotes, backslashes, Cyrillic UTF-8, control characters
    {
        const std::filesystem::path specialPath = tempDir / L"special_chars.json";
        const std::string specialName = "DNS \"Super\" \\ \xD0\xA2\xD0\xB5\xD1\x81\xD1\x82 \t \xD0\x9F\xD1\x80\xD0\xBE\xD1\x84\xD0\xB8\xD0\xBB\xD1\x8C \n Line 2";
        const std::string specialDesc = "Quotes: \"\", Path: C:\\Windows\\System32, Symbols: !@#$%^&*()_+-=";

        {
            ConfigManager cfgSpecial(specialPath);
            DnsProfile p;
            p.id = "special_id";
            p.name = specialName;
            p.description = specialDesc;
            p.primary_ipv4 = "1.2.3.4";
            bool added = cfgSpecial.add_profile(p);
            bool saved = cfgSpecial.save_to_file();
            TEST_CHECK(added && saved, "Saved special-character custom profile");
        }

        {
            ConfigManager cfgLoaded(specialPath);
            auto p = cfgLoaded.get_profile_by_id("special_id");
            TEST_CHECK(p.has_value() && p->name == specialName && p->description == specialDesc,
                       "Round-trip preserved quotes, backslashes, Cyrillic UTF-8, and control chars");
        }
    }

    // 4. Migration of legacy v2.0.1 fixture (hard-fail if fixture missing)
    {
        const std::filesystem::path fixturePath = repoRoot / L"tests" / L"fixtures" / L"profiles_v201.json";
        bool fixtureExists = std::filesystem::exists(fixturePath);
        TEST_CHECK(fixtureExists, "Located v2.0.1 fixture at tests/fixtures/profiles_v201.json");
        if (fixtureExists) {
            const std::filesystem::path tempV201Path = tempDir / L"profiles_v201_copy.json";
            bool copied = std::filesystem::copy_file(
                fixturePath, tempV201Path, std::filesystem::copy_options::overwrite_existing, ec);
            TEST_CHECK(copied && !ec, "Copied v2.0.1 fixture into isolated temp directory");

            ConfigManager cfgOld(tempV201Path);
            TEST_CHECK(cfgOld.get_active_profile_id() == "dhcp",
                       "Migrated v2.0.1 retired active_profile_id 'comss' safely falls back to 'dhcp'");
            TEST_CHECK(cfgOld.get_ui_style() == "graphite", "Migrated v2.0.1 missing ui_style defaults safely to 'graphite'");
            TEST_CHECK(cfgOld.get_all_profiles().size() == 17,
                       "Migrated v2.0.1 contains exactly 17 canonical profiles");

            for (const char* retiredId : {"comss", "malw", "astracat", "mafioznik", "shecan", "controld", "akile"}) {
                TEST_CHECK(!cfgOld.get_profile_by_id(retiredId).has_value(),
                           std::string("Migrated v2.0.1 purged retired built-in: ") + retiredId);
            }

            auto perevalMig = cfgOld.get_profile_by_id("pereval");
            TEST_CHECK(perevalMig.has_value() && perevalMig->primary_ipv4 == "153.80.200.170",
                       "Migrated v2.0.1 inserted missing 'pereval' preset");
            auto wlrusMig = cfgOld.get_profile_by_id("wlrus");
            TEST_CHECK(wlrusMig.has_value() && wlrusMig->primary_ipv4 == "95.85.240.254",
                       "Migrated v2.0.1 inserted missing 'wlrus' preset");
            auto webshiftMig = cfgOld.get_profile_by_id("webshift");
            TEST_CHECK(webshiftMig.has_value() && webshiftMig->primary_ipv4 == "31.31.207.68",
                       "Migrated v2.0.1 inserted missing 'webshift' preset");
            auto magicMig = cfgOld.get_profile_by_id("magicdns");
            TEST_CHECK(magicMig.has_value() && magicMig->primary_ipv4 == "109.120.187.249",
                       "Migrated v2.0.1 inserted missing 'magicdns' preset");
            auto lunemiMig = cfgOld.get_profile_by_id("lunemi");
            TEST_CHECK(lunemiMig.has_value() && lunemiMig->primary_ipv4 == "2.26.229.27",
                       "Migrated v2.0.1 inserted missing 'lunemi' preset");
            auto bezRu = cfgOld.get_profile_by_id("bezmezhau_ru");
            TEST_CHECK(bezRu.has_value() && bezRu->primary_ipv4 == "178.18.158.197",
                       "Migrated v2.0.1 inserted missing 'bezmezhau_ru' preset");
            auto dnsAiMigrated = cfgOld.get_profile_by_id("dns_ai");
            TEST_CHECK(dnsAiMigrated.has_value() &&
                       dnsAiMigrated->primary_ipv4 == "104.21.82.125" &&
                       dnsAiMigrated->doh_template == "https://cf.dns-ai.ru/dns-query" &&
                       dnsAiMigrated->is_smart_dns && dnsAiMigrated->is_builtin,
                       "Migrated v2.0.1 auto-inserted missing 'dns_ai' (DNS-AI DoH) preset");

            auto geohideMig = cfgOld.get_profile_by_id("geohide");
            TEST_CHECK(geohideMig.has_value() &&
                       geohideMig->primary_ipv4 == "143.20.64.192" &&
                       geohideMig->secondary_ipv4 == "37.221.93.128" &&
                       !pool_contains(geohideMig->ip_pool, "193.233.112.67"),
                       "Migrated v2.0.1 replaced retired GeoHide IPs with live preset IPs");
            auto bezMig = cfgOld.get_profile_by_id("bezmezhau");
            TEST_CHECK(bezMig.has_value() &&
                       bezMig->primary_ipv4 == "143.20.64.55" &&
                       bezMig->secondary_ipv4 == "31.58.216.201",
                       "Migrated v2.0.1 upgraded legacy Bezmezhau primary IP");
            auto geohideUsMig = cfgOld.get_profile_by_id("geohide_us");
            TEST_CHECK(geohideUsMig.has_value() &&
                       geohideUsMig->primary_ipv4 == "192.255.159.240" &&
                       geohideUsMig->secondary_ipv4 == "107.175.76.134",
                       "Migrated v2.0.1 upgraded legacy GeoHide US primary IP");
            auto zapretMig = cfgOld.get_profile_by_id("zapret");
            TEST_CHECK(zapretMig.has_value() &&
                       zapretMig->primary_ipv4 == "188.114.96.11" &&
                       zapretMig->secondary_ipv4 == "188.114.97.11" &&
                       !pool_contains(zapretMig->ip_pool, "83.217.211.149"),
                       "Migrated v2.0.1 replaced retired Zapret IP with live DoH preset IPs");
        }
    }

    // 5. Broken JSON handling and .broken-<timestamp> backup creation (wide path inspection)
    {
        const std::filesystem::path brokenPath = tempDir / L"quickdns_broken.json";
        {
            std::ofstream f(brokenPath, std::ios::out | std::ios::binary);
            f << "{ \"active_profile_id\": \"broken\", \"profiles\": [";
        }

        ConfigManager cfgBroken(brokenPath);
        auto all = cfgBroken.get_all_profiles();
        TEST_CHECK(!all.empty(), "Corrupted JSON recovered by restoring default presets");

        bool foundBackup = false;
        for (const auto& entry : std::filesystem::directory_iterator(tempDir, ec)) {
            std::wstring filename = entry.path().filename().wstring();
            if (filename.rfind(L"quickdns_broken.json.broken-", 0) == 0) {
                foundBackup = true;
                break;
            }
        }
        TEST_CHECK(foundBackup, "Corrupted JSON backed up to quickdns_broken.json.broken-<timestamp>");
    }

    // 6. Parity between res/default_profiles.json and ConfigManager::get_default_presets()
    {
        const std::filesystem::path defaultJsonPath = repoRoot / L"res" / L"default_profiles.json";
        bool exists = std::filesystem::exists(defaultJsonPath);
        TEST_CHECK(exists, "Located res/default_profiles.json for preset parity verification");
        if (exists) {
            std::ifstream f(defaultJsonPath, std::ios::in | std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            nlohmann::json root = nlohmann::json::parse(raw, nullptr, false);
            TEST_CHECK(!root.is_discarded() && root.is_object(), "res/default_profiles.json is valid JSON object");
            if (!root.is_discarded() && root.is_object()) {
                const auto presets = ConfigManager::get_default_presets();
                TEST_CHECK(root.value("active_profile_id", "") == "dhcp",
                           "res/default_profiles.json active_profile_id is 'dhcp'");
                if (root.contains("theme")) {
                    TEST_CHECK(root["theme"].is_string() && root["theme"].get<std::string>() == "dark",
                               "res/default_profiles.json theme is 'dark'");
                }
                const bool hasArr = root.contains("profiles") && root["profiles"].is_array();
                TEST_CHECK(hasArr && root["profiles"].size() == presets.size(),
                           "res/default_profiles.json preset count matches ConfigManager::get_default_presets()");
                if (hasArr && root["profiles"].size() == presets.size()) {
                    bool allMatch = true;
                    for (size_t i = 0; i < presets.size(); ++i) {
                        const auto& j = root["profiles"][i];
                        const auto& d = presets[i];
                        std::vector<std::string> jPool;
                        if (j.contains("ip_pool") && j["ip_pool"].is_array()) {
                            for (const auto& item : j["ip_pool"]) {
                                if (item.is_string()) jPool.push_back(item.get<std::string>());
                            }
                        }
                        const bool same =
                            j.value("id", "") == d.id &&
                            j.value("name", "") == d.name &&
                            j.value("description", "") == d.description &&
                            j.value("primary_ipv4", "") == d.primary_ipv4 &&
                            j.value("secondary_ipv4", "") == d.secondary_ipv4 &&
                            j.value("primary_ipv6", "") == d.primary_ipv6 &&
                            j.value("secondary_ipv6", "") == d.secondary_ipv6 &&
                            j.value("doh_template", "") == d.doh_template &&
                            j.value("is_builtin", false) == d.is_builtin &&
                            j.value("is_dhcp", false) == d.is_dhcp &&
                            j.value("is_smart_dns", false) == d.is_smart_dns &&
                            j.value("website_url", "") == d.website_url &&
                            j.value("unblocked_summary", "") == d.unblocked_summary &&
                            jPool == d.ip_pool;
                        if (!same) {
                            std::cout << "[DIFF] Mismatch at preset index " << i << " (id=" << d.id << ")" << std::endl;
                            allMatch = false;
                        }
                    }
                    TEST_CHECK(allMatch, "All fields of res/default_profiles.json match ConfigManager::get_default_presets()");
                }
            }
        }
    }

    // 7. ui_style JSON round-trip and invalid value sanitization on load
    {
        const std::filesystem::path stylePath = tempDir / L"ui_style_test.json";
        {
            ConfigManager cfgStyle(stylePath);
            TEST_CHECK(cfgStyle.get_ui_style() == "graphite", "Fresh config defaults ui_style to 'graphite'");
            cfgStyle.set_ui_style("liquid_glass");
            TEST_CHECK(cfgStyle.save_to_file(), "Saved config with ui_style='liquid_glass'");
        }
        {
            ConfigManager cfgStyleReload(stylePath);
            TEST_CHECK(cfgStyleReload.get_ui_style() == "liquid_glass",
                       "Reloaded config preserved ui_style='liquid_glass'");
            cfgStyleReload.set_ui_style("graphite");
            TEST_CHECK(cfgStyleReload.save_to_file(), "Saved config switched back to ui_style='graphite'");
        }
        {
            ConfigManager cfgStyleBack(stylePath);
            TEST_CHECK(cfgStyleBack.get_ui_style() == "graphite",
                       "Reloaded config preserved ui_style='graphite'");
        }

        // Inject invalid ui_style directly on disk and verify safe fallback to 'graphite'
        {
            std::ifstream in(stylePath, std::ios::in | std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            nlohmann::json root = nlohmann::json::parse(raw);
            root["ui_style"] = "invalid_glass_theme";
            std::ofstream out(stylePath, std::ios::out | std::ios::binary | std::ios::trunc);
            out << root.dump(2);
        }
        {
            ConfigManager cfgSanitized(stylePath);
            TEST_CHECK(cfgSanitized.get_ui_style() == "graphite",
                       "Invalid on-disk ui_style safely falls back to 'graphite'");
        }
    }

    // 8. Stale/retired built-in IP pruning, legacy default primary upgrade, and retired profile purge on reload
    {
        const std::filesystem::path stalePath = tempDir / L"stale_builtin_ips.json";
        {
            nlohmann::json root = {
                {"active_profile_id", "malw"},
                {"theme", "dark"},
                {"ui_style", "graphite"},
                {"profiles", nlohmann::json::array({
                    {
                        {"id", "malw"},
                        {"name", "Malw.link DNS"},
                        {"primary_ipv4", "179.254.166.171"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"179.254.166.171"}}
                    },
                    {
                        {"id", "geohide"},
                        {"name", "GeoHide DNS"},
                        {"primary_ipv4", "193.233.112.67"},
                        {"secondary_ipv4", "193.233.112.88"},
                        {"doh_template", "https://dns.geohide.ru/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"193.233.112.67", "193.233.112.88", "45.144.31.119", "162.248.241.106", "5.175.161.3"}}
                    },
                    {
                        {"id", "geohide_eu"},
                        {"name", "GeoHide EU"},
                        {"primary_ipv4", "5.175.161.3"},
                        {"secondary_ipv4", "45.13.237.213"},
                        {"doh_template", "https://eu.geohide.ru/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"5.175.161.3", "45.13.237.213", "37.230.192.51", "193.233.112.130", "5.175.161.40"}}
                    },
                    {
                        {"id", "geohide_us"},
                        {"name", "GeoHide US"},
                        {"primary_ipv4", "192.255.159.241"},
                        {"secondary_ipv4", "192.3.233.253"},
                        {"doh_template", "https://us.geohide.ru/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"192.255.159.241", "192.3.233.253", "162.248.241.106"}}
                    },
                    {
                        {"id", "bezmezhau"},
                        {"name", "Bezmezhau"},
                        {"primary_ipv4", "181.215.40.49"},
                        {"secondary_ipv4", "185.236.10.189"},
                        {"doh_template", "https://dns.bezmezhau.com/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"181.215.40.49", "143.20.64.55", "31.58.216.201", "185.236.10.189"}}
                    },
                    {
                        {"id", "bezmezhau_ru"},
                        {"name", "Bezmezhau RU"},
                        {"primary_ipv4", "185.236.10.189"},
                        {"secondary_ipv4", "31.58.216.201"},
                        {"doh_template", "https://sync.bezmezhau.com/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"185.236.10.189", "31.58.216.201", "143.20.64.55"}}
                    },
                    {
                        {"id", "dns_ai"},
                        {"name", "DNS-AI (DoH)"},
                        {"primary_ipv4", "194.87.196.13"},
                        {"secondary_ipv4", "45.151.102.219"},
                        {"doh_template", "https://dns.dns-ai.ru/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"194.87.196.13", "45.151.102.219"}}
                    },
                    {
                        {"id", "zapret"},
                        {"name", "Zapret DNS"},
                        {"primary_ipv4", "83.217.211.149"},
                        {"secondary_ipv4", ""},
                        {"doh_template", "https://dns.zapret.moe/dns-query"},
                        {"is_builtin", true},
                        {"is_dhcp", false},
                        {"is_smart_dns", true},
                        {"ip_pool", {"83.217.211.149"}}
                    },
                    {
                        {"id", "user_custom"},
                        {"name", "My Custom DNS"},
                        {"primary_ipv4", "193.233.112.67"},
                        {"secondary_ipv4", ""},
                        {"is_builtin", false},
                        {"is_dhcp", false},
                        {"is_smart_dns", false},
                        {"ip_pool", {"193.233.112.67"}}
                    },
                    {
                        {"id", "dhcp"},
                        {"name", "Автоматически (DHCP)"},
                        {"is_builtin", true},
                        {"is_dhcp", true},
                        {"is_smart_dns", false}
                    }
                })}
            };
            std::ofstream out(stalePath, std::ios::out | std::ios::binary | std::ios::trunc);
            out << root.dump(2);
        }

        ConfigManager cfgClean(stalePath);
        TEST_CHECK(cfgClean.get_active_profile_id() == "dhcp",
                   "Stale reload: retired active_profile_id 'malw' falls back to 'dhcp'");
        TEST_CHECK(!cfgClean.get_profile_by_id("malw").has_value(),
                   "Stale reload: retired built-in 'malw' purged");

        auto geohide = cfgClean.get_profile_by_id("geohide");
        TEST_CHECK(geohide.has_value() &&
                   geohide->primary_ipv4 == "143.20.64.192" &&
                   geohide->secondary_ipv4 == "37.221.93.128" &&
                   !pool_contains(geohide->ip_pool, "193.233.112.67") &&
                   !pool_contains(geohide->ip_pool, "193.233.112.88") &&
                   !pool_contains(geohide->ip_pool, "45.144.31.119") &&
                   !pool_contains(geohide->ip_pool, "162.248.241.106") &&
                   pool_contains(geohide->ip_pool, "143.20.64.192") &&
                   pool_contains(geohide->ip_pool, "5.175.161.3"),
                   "Stale reload: GeoHide dead IPs pruned and replaced with official preset IPs");

        auto geohideEu = cfgClean.get_profile_by_id("geohide_eu");
        TEST_CHECK(geohideEu.has_value() &&
                   geohideEu->primary_ipv4 == "5.175.161.3" &&
                   geohideEu->secondary_ipv4 == "45.131.64.204" &&
                   !pool_contains(geohideEu->ip_pool, "45.13.237.213") &&
                   !pool_contains(geohideEu->ip_pool, "37.230.192.51") &&
                   !pool_contains(geohideEu->ip_pool, "193.233.112.130") &&
                   !pool_contains(geohideEu->ip_pool, "5.175.161.40"),
                   "Stale reload: GeoHide EU kept live user primary, replaced retired secondary, pruned dead pool IPs");

        auto geohideUs = cfgClean.get_profile_by_id("geohide_us");
        TEST_CHECK(geohideUs.has_value() &&
                   geohideUs->primary_ipv4 == "192.255.159.240" &&
                   geohideUs->secondary_ipv4 == "107.175.76.134" &&
                   !pool_contains(geohideUs->ip_pool, "162.248.241.106"),
                   "Stale reload: GeoHide US upgraded legacy primary and pruned dead pool IP");

        auto bezmezhau = cfgClean.get_profile_by_id("bezmezhau");
        TEST_CHECK(bezmezhau.has_value() &&
                   bezmezhau->primary_ipv4 == "143.20.64.55" &&
                   bezmezhau->secondary_ipv4 == "31.58.216.201" &&
                   !pool_contains(bezmezhau->ip_pool, "185.236.10.189"),
                   "Stale reload: Bezmezhau upgraded primary and pruned RU-only 185.236.10.189");

        auto bezmezhauRu = cfgClean.get_profile_by_id("bezmezhau_ru");
        TEST_CHECK(bezmezhauRu.has_value() &&
                   bezmezhauRu->primary_ipv4 == "185.236.10.189" &&
                   bezmezhauRu->secondary_ipv4 == "178.18.158.197" &&
                   pool_contains(bezmezhauRu->ip_pool, "185.236.10.189") &&
                   pool_contains(bezmezhauRu->ip_pool, "178.18.158.197") &&
                   !pool_contains(bezmezhauRu->ip_pool, "143.20.64.55") &&
                   !pool_contains(bezmezhauRu->ip_pool, "31.58.216.201"),
                   "Stale reload: Bezmezhau RU retained RU IPs, pruned Global IPs, and merged 178.18.158.197");

        auto dnsAi = cfgClean.get_profile_by_id("dns_ai");
        TEST_CHECK(dnsAi.has_value() &&
                   dnsAi->primary_ipv4 == "104.21.82.125" &&
                   dnsAi->secondary_ipv4 == "172.67.157.232" &&
                   dnsAi->doh_template == "https://cf.dns-ai.ru/dns-query" &&
                   !pool_contains(dnsAi->ip_pool, "194.87.196.13") &&
                   !pool_contains(dnsAi->ip_pool, "45.151.102.219") &&
                   pool_contains(dnsAi->ip_pool, "104.21.82.125") &&
                   pool_contains(dnsAi->ip_pool, "172.67.157.232"),
                   "Stale reload: DNS-AI dead IPs pruned and replaced with Cloudflare DoH preset IPs");

        auto zapret = cfgClean.get_profile_by_id("zapret");
        TEST_CHECK(zapret.has_value() &&
                   zapret->primary_ipv4 == "188.114.96.11" &&
                   zapret->secondary_ipv4 == "188.114.97.11" &&
                   !pool_contains(zapret->ip_pool, "83.217.211.149"),
                   "Stale reload: Zapret dead IP pruned and replaced with official DoH preset IPs");

        auto userCustom = cfgClean.get_profile_by_id("user_custom");
        TEST_CHECK(userCustom.has_value() &&
                   !userCustom->is_builtin &&
                   userCustom->primary_ipv4 == "193.233.112.67",
                   "Stale reload: custom user profile preserved untouched");

        // 9. Reset built-in profile IPs to factory defaults
        auto defBezRu = ConfigManager::get_default_preset_by_id("bezmezhau_ru");
        TEST_CHECK(defBezRu.has_value() &&
                   defBezRu->primary_ipv4 == "178.18.158.197" &&
                   defBezRu->secondary_ipv4 == "185.236.10.189",
                   "get_default_preset_by_id returns factory preset for bezmezhau_ru");
        TEST_CHECK(!ConfigManager::get_default_preset_by_id("user_custom").has_value(),
                   "get_default_preset_by_id returns nullopt for custom profile");

        TEST_CHECK(cfgClean.reset_profile_ips_to_default("bezmezhau_ru"),
                   "reset_profile_ips_to_default succeeds for built-in bezmezhau_ru");
        auto bezRuReset = cfgClean.get_profile_by_id("bezmezhau_ru");
        TEST_CHECK(bezRuReset.has_value() &&
                   bezRuReset->primary_ipv4 == "178.18.158.197" &&
                   bezRuReset->secondary_ipv4 == "185.236.10.189" &&
                   bezRuReset->ip_pool.size() == 2,
                   "reset_profile_ips_to_default restores primary, secondary, and ip_pool");
        TEST_CHECK(!cfgClean.reset_profile_ips_to_default("dhcp"),
                   "reset_profile_ips_to_default rejects dhcp");
        TEST_CHECK(!cfgClean.reset_profile_ips_to_default("user_custom"),
                   "reset_profile_ips_to_default rejects custom profile");
    }

    std::filesystem::remove_all(tempDir, ec);

    std::cout << "========================================" << std::endl;
    std::cout << "Results: " << g_pass << " PASSED, " << g_fail << " FAILED" << std::endl;
    std::cout << "========================================" << std::endl;
    return (g_fail == 0) ? 0 : 1;
}

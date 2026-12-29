/* Host unit tests for logic.c (pure logic only, no LVGL / settings).
 * Build: cc -std=c99 -Wall -Wextra -I../main -o logic_test logic_test.c ../main/logic.c
 * The test provides the model_status_text() stub used by flows_for(); it
 * mirrors model.c's STATUS_TEXT table. */
#include "logic.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *STATUS_TEXT[] = {
    "Standby", "PV & Grid Supporting Loads", "Battery Discharging", "Fault", "Flash",
    "PV Charging", "Grid Charging", "PV & Grid Charging", "PV & Grid Charging + Bypass",
    "PV Charging + Bypass", "Grid Charging + Bypass", "Bypass", "PV Charging + Discharge"
};

const char *model_status_text(int code)
{
    if (code < 0 || code > 12) return "Unknown";
    return STATUS_TEXT[code];
}

static device_live_t mk_device(float batt_a, bool charging, bool discharging)
{
    device_live_t d = {0};
    d.batt_a = batt_a;
    d.charging = charging;
    d.discharging = discharging;
    return d;
}

static void test_battery_thresholds(void)
{
    /* Current sign wins above the 0.2 A threshold, even if the flags disagree. */
    device_live_t pos = mk_device(4.1f, true, false);
    assert(battery_is_charging(&pos));
    assert(!battery_is_discharging(&pos));
    device_live_t neg = mk_device(-4.1f, true, false);
    assert(!battery_is_charging(&neg));
    assert(battery_is_discharging(&neg));

    /* Near zero, the flags decide. */
    device_live_t idle = mk_device(0.0f, false, false);
    assert(!battery_is_charging(&idle));
    assert(!battery_is_discharging(&idle));
    device_live_t flag_chg = mk_device(0.1f, true, false);
    assert(battery_is_charging(&flag_chg));
    assert(!battery_is_discharging(&flag_chg));
    device_live_t flag_dis = mk_device(-0.1f, false, true);
    assert(!battery_is_charging(&flag_dis));
    assert(battery_is_discharging(&flag_dis));
    printf("PASS battery thresholds\n");
}

static void test_jk_fresh(void)
{
    device_live_t d = {0};
    d.jk_seen = true;
    d.jk_ms = 1000;
    assert(jk_fresh(&d, 1000 + JK_FRESH_MS));
    assert(!jk_fresh(&d, 1000 + JK_FRESH_MS + 1));
    d.jk_seen = false;
    assert(!jk_fresh(&d, 1000));
    printf("PASS jk_fresh\n");
}

static void test_soc_fresh(void)
{
    device_live_t d = {0};
    /* A current/voltage message makes jk_fresh() true but carries no SOC:
     * soc_fresh() must stay false so the display does not show 0%. */
    d.jk_seen = true;
    d.jk_ms = 1000;
    d.soc_seen = false;
    assert(jk_fresh(&d, 1000));
    assert(!soc_fresh(&d, 1000));
    d.soc_seen = true;
    d.soc_ms = 1000;
    assert(soc_fresh(&d, 1000));
    assert(soc_fresh(&d, 1000 + JK_FRESH_MS));
    assert(!soc_fresh(&d, 1000 + JK_FRESH_MS + 1));
    printf("PASS soc_fresh\n");
}

static void test_flows_offline_and_fault(void)
{
    device_live_t d = {0};
    d.status_code = 1;
    flow_info_t f = flows_for(true, DEV_VIEW_OFFLINE, &d, 0);
    assert(!f.pv && !f.grid && !f.load);
    assert(strcmp(f.load_from, "Unknown") == 0);
    assert(strcmp(f.batt, "Unknown") == 0);
    assert(strcmp(f.story, "No inverter data, so power flow is unknown.") == 0);

    d.status_code = 3;
    f = flows_for(true, DEV_VIEW_LIVE, &d, 0);
    assert(strcmp(f.load_from, "Stopped") == 0);
    assert(strcmp(f.batt, "Stopped") == 0);
    printf("PASS flows offline/fault\n");
}

static void test_flows_bms_states(void)
{
    device_live_t d = {0};
    d.status_code = 1;
    d.pv_w = 100; d.ac_in = 100; d.load_w = 100; d.grid_v = 230; d.metrics_valid = true;

    d.jk_seen = true; d.jk_ms = 1000;
    d.batt_a = 5.0f; d.batt_w = 1000;
    flow_info_t f = flows_for(true, DEV_VIEW_LIVE, &d, 1000);
    assert(f.pv && f.grid && f.load);
    assert(strcmp(f.batt, "Charging") == 0);
    assert(f.inv_to_batt && !f.batt_to_inv);
    assert(strcmp(f.load_from, "Solar and grid") == 0);

    d.batt_a = -5.0f;
    f = flows_for(true, DEV_VIEW_LIVE, &d, 1000);
    assert(strcmp(f.batt, "Discharging") == 0);
    assert(!f.inv_to_batt && f.batt_to_inv);

    d.batt_a = 0.0f;
    f = flows_for(true, DEV_VIEW_LIVE, &d, 1000);
    assert(strcmp(f.batt, "Idle") == 0);

    /* Has-BMS configured but stale: fall back, report stale. */
    f = flows_for(true, DEV_VIEW_LIVE, &d, 1000 + JK_FRESH_MS + 1);
    assert(strcmp(f.batt, "BMS stale") == 0);

    /* No BMS configured at all. */
    f = flows_for(false, DEV_VIEW_LIVE, &d, 1000);
    assert(strcmp(f.batt, "No BMS") == 0);
    printf("PASS flows BMS states\n");
}

static void test_flows_bypass_and_standby(void)
{
    device_live_t d = {0};
    d.status_code = 8; /* bypass, PV + grid */
    d.pv_w = 100; d.ac_chg = 100; d.load_w = 100; d.grid_v = 230; d.out_v = 230;
    flow_info_t f = flows_for(false, DEV_VIEW_LIVE, &d, 0);
    assert(f.bypass && f.pv && f.grid && f.load);
    assert(strcmp(f.load_from, "Grid bypass, with solar charging") == 0);

    d.status_code = 0; d.pv_w = 0; d.load_w = 0; d.out_v = 0;
    f = flows_for(false, DEV_VIEW_LIVE, &d, 0);
    assert(!f.load && strcmp(f.load_from, "No load (standby)") == 0);
    assert(strcmp(f.story, "The inverter is in standby. Nothing is feeding a load.") == 0);

    d.status_code = 2; d.load_w = 1234;
    f = flows_for(false, DEV_VIEW_LIVE, &d, 0);
    assert(strcmp(f.load_from, "Battery") == 0);
    assert(strstr(f.story, "The battery is feeding the 1234 W load.") != NULL);

    /* Stale view prepends "Last good reading: " */
    d.status_code = 1; d.pv_w = 100; d.load_w = 100; d.grid_v = 230;
    f = flows_for(false, DEV_VIEW_STALE, &d, 0);
    assert(strstr(f.story, "Last good reading:") != NULL);
    printf("PASS flows bypass/standby/stale\n");
}

static void test_cmd_table(void)
{
    /* Spot-check every entry of the cmd_defs table (one representative per row
     * plus the fallback for an unknown command). */
    assert(strcmp(cmd_leaf(CMD_START), "polling") == 0);
    assert(strcmp(cmd_word(CMD_START), "start") == 0);
    assert(strcmp(cmd_title(CMD_START), "Start polling?") == 0);
    assert(!cmd_uses_jk(CMD_START) && !cmd_is_strong(CMD_START));

    assert(strcmp(cmd_leaf(CMD_ON), "toggle") == 0);
    assert(strcmp(cmd_word(CMD_ON), "on") == 0);
    assert(!cmd_uses_jk(CMD_ON) && cmd_is_strong(CMD_ON));

    assert(strcmp(cmd_leaf(CMD_PRIO_SBU), "output") == 0);
    assert(strcmp(cmd_word(CMD_PRIO_SBU), "sbu") == 0);
    assert(!cmd_uses_jk(CMD_PRIO_SBU) && !cmd_is_strong(CMD_PRIO_SBU));

    assert(strcmp(cmd_leaf(CMD_CHARGER_SOLAR), "charger") == 0);
    assert(strcmp(cmd_word(CMD_CHARGER_SOLAR), "solar") == 0);
    assert(strcmp(cmd_leaf(CMD_CHARGER_SOLAR_UTILITY), "charger") == 0);
    assert(strcmp(cmd_word(CMD_CHARGER_SOLAR_UTILITY), "solarutility") == 0);
    assert(strcmp(cmd_leaf(CMD_CHARGER_ONLY_SOLAR), "charger") == 0);
    assert(strcmp(cmd_word(CMD_CHARGER_ONLY_SOLAR), "onlysolar") == 0);
    assert(!cmd_uses_jk(CMD_CHARGER_ONLY_SOLAR) && !cmd_is_strong(CMD_CHARGER_ONLY_SOLAR));

    assert(strcmp(cmd_leaf(CMD_CHG_ON), "charging") == 0);
    assert(strcmp(cmd_word(CMD_CHG_ON), "on") == 0);
    assert(cmd_uses_jk(CMD_CHG_ON) && !cmd_is_strong(CMD_CHG_ON));

    assert(strcmp(cmd_leaf(CMD_DIS_OFF), "discharging") == 0);
    assert(strcmp(cmd_word(CMD_DIS_OFF), "off") == 0);
    assert(cmd_uses_jk(CMD_DIS_OFF) && cmd_is_strong(CMD_DIS_OFF));

    assert(strcmp(cmd_leaf(CMD_EMG_ON), "emergency") == 0);
    assert(strcmp(cmd_word(CMD_EMG_ON), "on") == 0);
    assert(cmd_uses_jk(CMD_EMG_ON) && cmd_is_strong(CMD_EMG_ON));

    assert(strcmp(cmd_leaf(CMD_RESET), "reset") == 0);
    assert(strcmp(cmd_word(CMD_RESET), "reset") == 0);
    assert(!cmd_uses_jk(CMD_RESET) && cmd_is_strong(CMD_RESET));

    assert(strcmp(cmd_leaf((cmd_id_t)99), "reset") == 0);
    assert(strcmp(cmd_word((cmd_id_t)99), "reset") == 0);
    assert(!cmd_uses_jk((cmd_id_t)99) && !cmd_is_strong((cmd_id_t)99));
    printf("PASS cmd table\n");
}

static void test_battery_time_estimate(void)
{
    char buf[32];
    device_live_t d = {0};
    d.estimate_valid = true;
    d.estimate_ms = 1000;
    d.time_to_full_h = 2.25f;
    d.time_to_empty_h = -1.0f;
    d.batt_a = 5.0f; /* charging */
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "ETA full 2h 15m") == 0);

    d.batt_a = -5.0f;
    d.time_to_full_h = -1.0f;
    d.time_to_empty_h = 3.6667f; /* 3h 40m */
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "ETA empty 3h 40m") == 0);

    /* 100% / 0% SOC: estimate 0 is still valid. */
    d.time_to_empty_h = 0.0f;
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "ETA empty 0h 0m") == 0);

    /* Stale estimate (> JK_FRESH_MS) -> "—". */
    battery_time_estimate_text(&d, 1000 + JK_FRESH_MS + 1, buf, sizeof(buf));
    assert(strcmp(buf, "—") == 0);

    /* Invalid estimate -> "—". */
    d.estimate_valid = false;
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "—") == 0);

    /* Idle / no direction: charging with only empty estimate -> "—". */
    d.estimate_valid = true;
    d.batt_a = 0.0f;
    d.charging = false;
    d.discharging = false;
    d.time_to_full_h = -1.0f;
    d.time_to_empty_h = 1.0f;
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "—") == 0);

    char cap[16];
    char val[16];
    d.estimate_valid = true;
    d.estimate_ms = 1000;
    d.batt_a = 5.0f;
    d.time_to_full_h = 2.25f;
    d.time_to_empty_h = -1.0f;
    battery_eta_block(&d, 1000, cap, sizeof(cap), val, sizeof(val));
    assert(strcmp(cap, "ETA FULL") == 0);
    assert(strcmp(val, "2h 15m") == 0);

    d.batt_a = -5.0f;
    d.time_to_full_h = -1.0f;
    d.time_to_empty_h = 3.6667f;
    battery_eta_block(&d, 1000, cap, sizeof(cap), val, sizeof(val));
    assert(strcmp(cap, "ETA EMPTY") == 0);
    assert(strcmp(val, "3h 40m") == 0);

    d.batt_a = 0.0f;
    d.charging = false;
    d.discharging = false;
    battery_eta_block(&d, 1000, cap, sizeof(cap), val, sizeof(val));
    assert(strcmp(cap, "ETA") == 0);
    assert(strcmp(val, "-") == 0);

    d.batt_a = 5.0f;
    battery_eta_block(&d, 1000 + JK_FRESH_MS + 1, cap, sizeof(cap), val, sizeof(val));
    assert(strcmp(cap, "ETA FULL") == 0);
    assert(strcmp(val, "-") == 0);

    /* Near-zero slope garbage from MQTT must not render as hours. */
    d.estimate_valid = true;
    d.estimate_ms = 1000;
    d.batt_a = 5.0f;
    d.time_to_full_h = 137579060002816.0f;
    d.time_to_empty_h = -1.0f;
    battery_time_estimate_text(&d, 1000, buf, sizeof(buf));
    assert(strcmp(buf, "—") == 0);
    battery_eta_block(&d, 1000, cap, sizeof(cap), val, sizeof(val));
    assert(strcmp(val, "-") == 0);
    printf("PASS battery_time_estimate\n");
}

static void test_home_paging(void)
{
    /* Page counts: 0 devices -> 0 pages; 1..4 at count 1/2/4. */
    assert(home_page_count(0, 1) == 0);
    assert(home_page_count(1, 1) == 1);
    assert(home_page_count(2, 1) == 2);
    assert(home_page_count(2, 2) == 1);
    assert(home_page_count(3, 2) == 2);
    assert(home_page_count(4, 2) == 2);
    assert(home_page_count(4, 4) == 1);
    assert(home_page_count(2, 4) == 1);
    assert(home_page_count(4, 0) == 1);
    /* Views: 0/1/2/3+ cards -> 0/1/2/3. */
    assert(home_view_for_page(0) == 0);
    assert(home_view_for_page(1) == 1);
    assert(home_view_for_page(2) == 2);
    assert(home_view_for_page(3) == 3);
    assert(home_view_for_page(4) == 3);
    /* Labels. */
    assert(strcmp(home_count_label(1), "1 device") == 0);
    assert(strcmp(home_count_label(2), "2 devices") == 0);
    assert(strcmp(home_count_label(4), "4 devices") == 0);
    assert(strcmp(home_count_label(3), "All") == 0);
    /* Circular wrap (v1.1.3): stepping past the last page wraps to 0 and
     * stepping before page 0 wraps to the last page. */
    assert(home_next_page(0, 3, +1) == 1);
    assert(home_next_page(1, 3, +1) == 2);
    assert(home_next_page(2, 3, +1) == 0);
    assert(home_next_page(0, 3, -1) == 2);
    assert(home_next_page(1, 3, -1) == 0);
    assert(home_next_page(2, 3, -1) == 1);
    assert(home_next_page(1, 2, -1) == 0);
    assert(home_next_page(0, 2, -1) == 1);
    assert(home_next_page(1, 2, +1) == 0);
    assert(home_next_page(0, 3, 0) == 0);
    assert(home_next_page(2, 3, +2) == 1);
    assert(home_next_page(0, 3, -4) == 2);
    assert(home_next_page(1, 1, +1) == 1);
    assert(home_next_page(0, 1, -1) == 0);
    assert(home_next_page(0, 0, +1) == 0);
    printf("PASS home paging\n");
}

int main(void)
{
    test_battery_thresholds();
    test_jk_fresh();
    test_soc_fresh();
    test_flows_offline_and_fault();
    test_flows_bms_states();
    test_flows_bypass_and_standby();
    test_cmd_table();
    test_battery_time_estimate();
    test_home_paging();
    printf("All logic tests passed\n");
    return 0;
}

#pragma once

#include <nlohmann/json.hpp>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace TestHarness
{
// Describe the requested route even on refusal. Never infer success, or trust a client's claim of player input.
[[nodiscard]] inline nlohmann::json CommandUse(const nlohmann::json& acRequest)
{
    const auto text = [&](const char* acpName) -> std::string_view {
        const auto it = acRequest.find(acpName);
        return it != acRequest.end() && it->is_string() ? it->get_ref<const std::string&>() : std::string_view{};
    };
    const auto oneOf = [](std::string_view aName, std::initializer_list<std::string_view> aNames) {
        return std::ranges::find(aNames, aName) != aNames.end();
    };
    const auto command = text("cmd");
    if (oneOf(command, {"key", "mouse", "char", "input", "act", "act_cancel"}))
        return {{"route", "input"}, {"staging", false}};
    if (command == "console")
        return {{"route", "console"}, {"staging", true}}; // Arbitrary lines, including batches.
    if (oneOf(command, {"join_world", "disconnect", "leave_session", "leave_on_copy", "reload", "close_window",
                        "bug_report"}))
        return {{"route", "control"}, {"staging", true}};

    const auto read = [] { return nlohmann::json{{"route", "observation"}, {"staging", false}}; };
    const auto fixture = [] { return nlohmann::json{{"route", "fixture"}, {"staging", true}}; };
    const auto engine = [] { return nlohmann::json{{"route", "engine"}, {"staging", true}}; };

    // Presence selects the write path even for false, zero or releasing a hold.
    if (command == "trainings")
        return acRequest.contains("set") ? fixture() : read();
    if (command == "info_said")
        return acRequest.contains("said") ? fixture() : read();
    if (command == "script_var" || command == "difficulty")
        return acRequest.contains("value") ? fixture() : read();
    if (command == "clip_loads")
        return acRequest.contains("hold") ? fixture() : read();
    if (command == "papyrus_call")
    {
        const auto type = text("class");
        const auto function = text("function");
        if ((type == "Actor" && function == "HasLOS") || (type == "Scene" && function == "IsPlaying"))
            return read();
        return engine();
    }
    if (command == "crime")
    {
        const auto action = text("action");
        if (!acRequest.contains("action") ||
            oneOf(action, {"read", "known_crime", "owns", "knowledge", "reaction", "detection", "jail_state",
                           "actor_state", "stealth_meter", "trespass_state"}))
            return read();
        if (oneOf(action, {"lock_check", "lock_unlock", "theft", "pickpocket", "assault", "murder", "pay"}))
            return engine();
        return fixture();
    }

    // Direct entry into an engine action skips its initiating input, even if downstream gameplay runs normally.
    if (oneOf(command, {"activate", "dialogue_pick", "force_greet", "interrupt", "main_menu", "scan_saves",
                        "drop", "strip", "unequip_all", "clear_voice", "path_request"}))
        return engine();

    // ItemFixture::Store bypasses ContainerMenu both for a posted holder move and for direct RemoveItem.
    if (oneOf(command, {"store", "give_item", "temper", "favorite", "clear_map_marker",
                        "face", "place", "aim_swing", "first_person", "third_person", "lower_hands", "move_actor",
                        "put_package", "copy_do_nothing", "store_package_in_extra",
                        "world_freeze", "step", "freeze", "wake", "body_velocity",
                        "form_load", "lock", "door_open", "form_known", "quest_force_alias", "quest_allow_rerun",
                        "promote_reference", "demote_reference"}))
        return fixture();

    // Positive list so a new command cannot silently pass as a read. Trace settings only affect observation.
    if (oneOf(command, {
            "status", "perf", "sample", "sample_result", "heap", "log_trail", "console_result", "hud_messages",
            "screen", "sky", "senses", "dialogue", "package_condition", "follower_status", "dialogue_trace",
            "save_folder", "save_records", "character", "actor_timings", "retirement", "mount_status", "death_status",
            "quest_status", "pair_status", "population", "gait", "pickup_status", "carry_status", "holder_status",
            "steam_status", "session_ui", "session_face", "current_character", "flush_log", "counters", "exchanges", "body_settings", "memory_sites",
            "stack_walk_check", "clock", "scheduled", "input_state", "ui_element", "clipboard", "last_swing",
            "act_state", "activate_text", "swing_cast", "map_status", "menu_var", "menu_texts", "menu_flags", "activate_watch",
            "quest_fragments_reset", "quest_fragments", "story_trace", "change_log_reset", "change_log", "form", "quest",
            "actor", "actor_place", "commanded", "factions", "actor_pools", "npc_templates", "combat_targets", "sight",
            "is_current_package", "faction_rank", "relationship_rank", "name_data", "spell_effect", "reference_effects", "camera",
            "path_probe", "records", "player_record", "guest_item_count", "player_state", "world_clock", "controller",
            "ragdoll", "skeleton", "ragdoll_contacts", "body_trace", "jitter", "ray", "surroundings", "terrain",
            "terrain_result", "global", "door_lock", "form_save", "world_state", "objects", "destruction", "ref_enabled",
            "question", "judged_line", "info_responses", "info_conditions", "kill_move_check", "anim_trace",
            "clip_waits", "graph_stream", "graph_bool", "graph_bools", "graph_state", "graph_machines", "skill", "recipe", "knowledge",
            "container_items", "item_count", "item_stacks", "stack_extras", "script_state", "papyrus_result",
            "engine_events", "script_stacks", "global_natives"}))
        return read();
    return {{"route", "unclassified"}};
}
} // namespace TestHarness

local tr = aegisub.gettext

script_name = tr"Snap to Keyframes"
script_description = tr"Snap selected subtitle start and end times to nearby video keyframes"
script_author = "Aegisub-next"
script_version = "1.0"

local function show_notice(message)
    aegisub.dialog.display(
        {
            { class = "label", x = 0, y = 0, width = 1, height = 1, label = message }
        },
        { tr"OK" },
        { ok = tr"OK", cancel = tr"OK" }
    )
end

local function collect_selected_dialogues(subs, sel)
    local targets = {}
    if type(sel) ~= "table" then
        return targets
    end
    local seen = {}
    for i = 1, #sel do
        local idx = sel[i]
        if type(idx) == "number" and idx >= 1 and idx <= #subs and not seen[idx] then
            local line = subs[idx]
            if line and line.class == "dialogue" then
                seen[idx] = true
                targets[#targets + 1] = idx
            end
        end
    end
    return targets
end

local function build_keyframe_times(keyframes)
    local times = {}
    for i = 1, #keyframes do
        local ms = aegisub.ms_from_frame(keyframes[i])
        if ms ~= nil then
            times[#times + 1] = ms
        end
    end
    if #times == 0 then
        return times
    end
    table.sort(times)
    local unique = { times[1] }
    for i = 2, #times do
        if times[i] ~= unique[#unique] then
            unique[#unique + 1] = times[i]
        end
    end
    return unique
end

-- Find the nearest keyframe timestamp within [kf - before_ms, kf + after_ms].
-- before_ms: max distance when timestamp <= keyframe (keyframe - timestamp <= before_ms)
-- after_ms:  max distance when timestamp >= keyframe (timestamp - keyframe <= after_ms)
local function find_nearest_keyframe(t, kf_times, before_ms, after_ms)
    local lo, hi = 1, #kf_times
    while lo <= hi do
        local mid = math.floor((lo + hi) / 2)
        local v = kf_times[mid]
        if v == t then
            return v
        elseif v < t then
            lo = mid + 1
        else
            hi = mid - 1
        end
    end

    -- hi is largest index with kf_times[hi] < t (if >= 1)
    -- lo is smallest index with kf_times[lo] > t (if <= #kf_times)
    local best_time = nil
    local best_dist = nil

    if hi >= 1 then
        local d_after = t - kf_times[hi]
        if d_after <= after_ms then
            best_time = kf_times[hi]
            best_dist = d_after
        end
    end

    if lo <= #kf_times then
        local d_before = kf_times[lo] - t
        if d_before <= before_ms then
            if best_dist == nil or d_before < best_dist then
                best_time = kf_times[lo]
                best_dist = d_before
            end
        end
    end

    return best_time
end

local function snap_to_keyframes(subs, sel)
    local targets = collect_selected_dialogues(subs, sel)
    if #targets == 0 then
        show_notice(tr"No subtitle lines are selected. Please select at least one subtitle line first.")
        return
    end

    local keyframes = aegisub.keyframes()
    if not keyframes or #keyframes == 0 then
        show_notice(tr"No keyframes are loaded. Please open a video or load a keyframes file first.")
        return
    end

    local kf_times = build_keyframe_times(keyframes)
    if #kf_times == 0 then
        show_notice(tr"No video or timecodes are loaded. Cannot convert keyframes to timestamps.")
        return
    end

    local btn_snap = tr"Snap"
    local btn_cancel = tr"Cancel"

    local dialog_config = {
        {
            class = "checkbox", name = "skip_comments", x = 0, y = 0, width = 3, height = 1,
            label = tr"Skip comment lines", value = true
        },
        {
            class = "checkbox", name = "snap_start", x = 0, y = 1, width = 1, height = 1,
            label = tr"Snap start time", value = true
        },
        {
            class = "checkbox", name = "snap_end", x = 1, y = 1, width = 2, height = 1,
            label = tr"Snap end time", value = true
        },
        { class = "label", x = 0, y = 2, width = 1, height = 1, label = tr"Before keyframe (ms):" },
        {
            class = "intedit", name = "before_ms", x = 1, y = 2, width = 2, height = 1,
            value = 250, min = 0, max = 5000,
            hint = tr"Snap timestamps up to this many milliseconds before a keyframe"
        },
        { class = "label", x = 0, y = 3, width = 1, height = 1, label = tr"After keyframe (ms):" },
        {
            class = "intedit", name = "after_ms", x = 1, y = 3, width = 2, height = 1,
            value = 250, min = 0, max = 5000,
            hint = tr"Snap timestamps up to this many milliseconds after a keyframe"
        }
    }

    local btn, res = aegisub.dialog.display(dialog_config, { btn_snap, btn_cancel }, { ok = btn_snap, cancel = btn_cancel })
    if not btn or btn == btn_cancel then
        return
    end

    if not res.snap_start and not res.snap_end then
        return
    end

    local processable = {}
    for i = 1, #targets do
        local idx = targets[i]
        local line = subs[idx]
        if not (res.skip_comments and line.comment) then
            processable[#processable + 1] = idx
        end
    end

    if #processable == 0 then
        show_notice(tr"No processable subtitle lines are selected.")
        return
    end

    local before_ms = math.max(0, tonumber(res.before_ms) or 0)
    local after_ms = math.max(0, tonumber(res.after_ms) or 0)

    local changed = 0
    for i = 1, #processable do
        local idx = processable[i]
        local line = subs[idx]
        local orig_start = line.start_time
        local orig_end = line.end_time
        local new_start = orig_start
        local new_end = orig_end

        if res.snap_start then
            local snapped = find_nearest_keyframe(orig_start, kf_times, before_ms, after_ms)
            if snapped ~= nil then
                new_start = snapped
            end
        end

        if res.snap_end then
            local snapped = find_nearest_keyframe(orig_end, kf_times, before_ms, after_ms)
            if snapped ~= nil then
                new_end = snapped
            end
        end

        -- Boundary protection: preserve positive duration (start < end)
        if orig_start < orig_end and new_start >= new_end then
            local start_changed = (new_start ~= orig_start)
            local end_changed = (new_end ~= orig_end)
            if start_changed and not end_changed then
                new_start = orig_start
            elseif end_changed and not start_changed then
                new_end = orig_end
            elseif start_changed and end_changed then
                local keep_start_ok = (new_start < orig_end)
                local keep_end_ok = (orig_start < new_end)
                if keep_start_ok and not keep_end_ok then
                    new_end = orig_end
                elseif keep_end_ok and not keep_start_ok then
                    new_start = orig_start
                elseif keep_start_ok and keep_end_ok then
                    if math.abs(new_start - orig_start) <= math.abs(new_end - orig_end) then
                        new_end = orig_end
                    else
                        new_start = orig_start
                    end
                else
                    new_start = orig_start
                    new_end = orig_end
                end
            end
        elseif orig_start <= orig_end and new_start > new_end then
            new_start = orig_start
            new_end = orig_end
        end

        if new_start ~= orig_start or new_end ~= orig_end then
            line.start_time = new_start
            line.end_time = new_end
            subs[idx] = line
            changed = changed + 1
        end
    end

    if changed > 0 then
        aegisub.set_undo_point(script_name)
    end
end

aegisub.register_macro(script_name, script_description, snap_to_keyframes)

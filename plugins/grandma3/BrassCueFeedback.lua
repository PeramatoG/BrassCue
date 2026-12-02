-- BrassCue - GPL-3.0. Standalone grandMA3 feedback component.
-- Use the OUT row (BrassCue port 8001). The row adds its prefix automatically.
local OSC_ROW = 2
local POLL_SECONDS = 0.075
local RESNAPSHOT_TICKS = 40
local ALIVE_TICKS = 6

-- Set pool/page to 0 to follow the selected pool/current executor page.
-- Add fixed-page rows for fixed mappings. master enables a verified Master fader.
local WATCH = {
    {pool = 0, page = 0, executor = 201, master = true},
}

local BASE = "/brasscue/ma3/feedback/v1/"
local ROW_TAGS = "iiiisfis"
local RUN = "BrassCueFeedbackV1Running"
local GENERATION = "BrassCueFeedbackV1Generation"

local function attempt(get)
    local ok, value = pcall(get)
    if ok then return value end
end

local function valid(handle)
    return handle ~= nil and attempt(function() return IsObjectValid(handle) end) == true
end

local function integer(value, minimum, maximum)
    local n = tonumber(value)
    if n and n >= minimum and n <= maximum and n % 1 == 0 then return n end
end

local function number_of(handle)
    if not valid(handle) then return nil end
    return integer(attempt(function() return handle.No end), 1, 9999) or
        integer(attempt(function() return handle.index end), 1, 9999)
end

local function format_level(level)
    return (string.format("%.3f", level):gsub(",", "."))
end

local function object_key(object)
    local address = attempt(function() return object:ToAddr() end)
    if type(address) ~= "string" or #address > 48 or #address < 1 then
        address = tostring(object)
    end
    -- Keep only literal address characters for the MA command line. Hex preserves identity.
    if #address < 1 or #address > 48 then return nil end
    return (address:gsub(".", function(c) return string.format("%02x", string.byte(c)) end))
end

local function create_row(target, executors)
    local pool, page, id = target.pool, target.page, target.executor
    local status, token, level, playing, object = 0, "-", "-1.0", -1, "-"
    local executor = executors and executors[id]
    if executors and not executor then
        status = 1
    elseif valid(executor) then
        local ok, assigned = pcall(function() return executor.Object end)
        if ok and assigned == nil then
            local proxy = attempt(function() return executor.Exec end)
            if proxy == nil or proxy == "" then status = 1 end
        elseif valid(assigned) then
            local key = object_key(assigned)
            if key then
                status, object = 2, key
                local active = attempt(function() return assigned:HasActivePlayback() end)
                if active == true or active == 1 then playing = 1 end
                if active == false or active == 0 then playing = 0 end
                local fader = attempt(function() return executor.Fader end)
                local name = tostring(fader):lower()
                if target.master and (name == "master" or name == "fadermaster") then
                    local value = attempt(function()
                        return executor:GetFader({token = "FaderMaster", faderDisabled = false})
                    end)
                    if type(value) == "number" and value >= 0 and value <= 100 then
                        token, level = "FaderMaster", format_level(value)
                    end
                end
            end
        end
    end
    return table.concat({pool, page, id, status, token, level, playing, object}, ",")
end

local function scan(pool, page, active_pool, active_page)
    local lists, targets, keys = {}, {}, {}
    for _, mapping in ipairs(WATCH) do
        local target = {pool = mapping.pool == 0 and pool or mapping.pool,
                        page = mapping.page == 0 and page or mapping.page,
                        executor = mapping.executor, master = mapping.master}
        local key = target.pool .. "/" .. target.page .. "/" .. target.executor
        if not targets[key] then
            keys[#keys + 1], targets[key] = key, target
        elseif target.master then
            targets[key].master = true
        end
    end
    local rows = {}
    for index, key in ipairs(keys) do
        local target = targets[key]
        local page_key = target.pool .. "/" .. target.page
        if lists[page_key] == nil then
            local page_handle
            if target.pool == pool and target.page == page then
                page_handle = active_page
            else
                page_handle = attempt(function()
                    local data_pool = target.pool == pool and active_pool or
                        ShowData().DataPools[target.pool]
                    if valid(data_pool) then return data_pool.Pages[target.page] end
                end)
            end
            local children = valid(page_handle) and attempt(function() return page_handle:Children() end)
            local by_number = false
            if type(children) == "table" then
                by_number = {}
                for _, object in ipairs(children) do
                    local id = number_of(object)
                    if id then by_number[id] = object end
                end
            end
            lists[page_key] = by_number
        end
        local by_number = lists[page_key]
        if target.pool == pool and target.page == page and by_number then
            -- For the active page, cross-check MA's direct handle where it is available.
            local direct = attempt(function() return GetExecutor(target.executor) end)
            if valid(direct) and number_of(direct) == target.executor then
                by_number[target.executor] = direct
            end
        end
        rows[index] = create_row(target, by_number)
    end
    return rows
end

local function next_generation()
    local previous = _G[GENERATION]
    local seconds, counter = os.time(), 1
    if previous and previous.seconds >= seconds then
        seconds, counter = previous.seconds, previous.counter + 1
    end
    if counter > 999999 then seconds, counter = seconds + 1, 1 end
    _G[GENERATION] = {seconds = seconds, counter = counter}
    return string.format("%010d-%06d", seconds, counter)
end

local function main()
    if _G[RUN] then
        _G[RUN].stop = true
        return
    end
    if #WATCH > 32 or not integer(OSC_ROW, 1, 9999) or
        POLL_SECONDS < 0.05 or POLL_SECONDS > 0.2 or RESNAPSHOT_TICKS < 10 then
        Printf("BrassCue Feedback: invalid row, timing or more than 32 watch entries")
        return
    end
    for _, target in ipairs(WATCH) do
        if not integer(target.pool, 0, 9999) or not integer(target.page, 0, 9999) or
            not integer(target.executor, 1, 9999) then
            Printf("BrassCue Feedback: invalid executor watch entry")
            return
        end
    end
    local run = {stop = false}
    _G[RUN] = run
    local generation, sequence, ticks = next_generation(), 0, 0
    local pool, page, snapshot, previous, next_index = nil, nil, nil, {}, 1

    local function transmit(path, types, payload)
        local header = table.concat({generation, sequence, pool, page}, ",")
        return pcall(Cmd, string.format('SendOSC %d "%s%s,%s,%s%s"', OSC_ROW, BASE,
            path, "siii" .. types, header, payload and ("," .. payload) or ""))
    end

    local ok, error_message = pcall(function()
        while not run.stop do
            local data_pool, page_handle = attempt(DataPool), attempt(CurrentExecPage)
            local current_pool, current_page = number_of(data_pool), number_of(page_handle)
            if not current_pool or not current_page then
                pool, page, snapshot, previous, ticks = nil, nil, nil, {}, 0
            else
                ticks = ticks + 1
                local changed = pool ~= current_pool or page ~= current_page
                pool, page = current_pool, current_page
                if changed or (not snapshot and ticks >= RESNAPSHOT_TICKS) then
                    snapshot = scan(pool, page, data_pool, page_handle)
                    next_index, ticks, sequence = 1, 0, sequence + 1
                end
                if snapshot then
                    if #snapshot == 0 then transmit("snapshot", "ii", "0,0") end
                    local last = math.min(#snapshot, next_index + 7)
                    for i = next_index, last do
                        transmit("snapshot", "ii" .. ROW_TAGS, #snapshot .. "," .. i .. "," .. snapshot[i])
                    end
                    next_index = last + 1
                    if next_index > #snapshot then previous, snapshot = snapshot, nil end
                else
                    local rows = scan(pool, page, data_pool, page_handle)
                    local budget = 4
                    for i, row in ipairs(rows) do
                        if row ~= previous[i] and budget > 0 then
                            sequence, budget = sequence + 1, budget - 1
                            transmit("delta", ROW_TAGS, row)
                            previous[i] = row
                        end
                    end
                    if ticks % ALIVE_TICKS == 0 then transmit("alive", "", nil) end
                end
            end
            coroutine.yield(POLL_SECONDS)
        end
    end)
    if pool and page then
        sequence = sequence + 1
        transmit("stop", "", nil)
    end
    if _G[RUN] == run then _G[RUN] = nil end
    if not ok then Printf("BrassCue Feedback stopped: " .. tostring(error_message)) end
end

return main

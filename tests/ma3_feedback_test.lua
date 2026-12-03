-- BrassCue - GPL-3.0. Simulated grandMA3 Lua host, including scheduling.
local commands = {}
function Cmd(command) commands[#commands + 1] = command end
function Printf(message) error(message) end
function IsObjectValid(handle) return type(handle) == "table" and handle.valid ~= false end

local value, current_page, assigned, active = 50, 1, true, true
local sequence = {
    ToAddr = function() return "Sequence 42" end,
    HasActivePlayback = function() return active end,
}
local executor = {
    No = 201, Fader = "Master", Object = sequence,
    GetFader = function(_, config)
        assert(config.token == "FaderMaster" and config.faderDisabled == false)
        return value
    end,
}
local page = {
    No = 1,
    Children = function() if assigned then return {executor} end return {} end,
}
local pool = {No = 1, Pages = {[1] = page, [2] = page}}
function CurrentExecPage() page.No = current_page; return page end
function DataPool() return pool end
function GetExecutor(number) if assigned and number == 201 then return executor end end

local plugin = dofile(arg[1])
local host = coroutine.create(plugin)
local function tick()
    local ok, err = coroutine.resume(host)
    assert(ok, tostring(err))
end
local function last(path)
    local command = commands[#commands]
    assert(command:find("/brasscue/ma3/feedback/v1/" .. path .. ",", 1, true), command)
    assert(not command:find("/gma3/", 1, true))
    return command
end

tick()
assert(last("snapshot"):find(",siiiii" .. "iiiisfis,", 1, true))
assert(last("snapshot"):find(",2,FaderMaster,50.000,1,", 1, true))
local count = #commands
tick()
assert(#commands == count)
value, active = 100, false
tick()
assert(last("delta"):find(",FaderMaster,100.000,0,", 1, true))
assigned, current_page = false, 2
tick()
assert(last("snapshot"):find(",1,2,1,1,1,2,201,1,-,-1.0,-1,-", 1, true))
assigned, executor.Fader = true, "Temp"
tick()
assert(last("delta"):find(",201,2,-,-1.0,0,", 1, true))
plugin() -- toggles the existing instance
tick()
assert(last("stop"))
assert(coroutine.status(host) == "dead")
local before = #commands
host = coroutine.create(plugin)
tick()
assert(#commands == before + 1 and last("snapshot"))
plugin()
tick()

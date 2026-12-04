-- Stalker2Bench: deterministic automated benchmark controller for S.T.A.L.K.E.R. 2 (UE4SS Lua).
-- Hotkeys:
--   F9  : 120s warmup + 60 x 360-deg camera sweeps (21600 deg total, 1800s) -> single CSV
--   F10 : 120s warmup + 30 x [15s run + 12.5s rest + 2.5s 180-deg turn] x 2 (60s/cycle, 1800s) -> single CSV
--   F12 : Abort active warmup/run and restore initial camera rotation

local UEHelpers = require("UEHelpers")

local STEP_MS = 16

local function resolveModDir()
    local ok, src = pcall(function() return debug.getinfo(1, "S").source end)
    if ok and type(src) == "string" then
        local dir = src:match("^@?(.+)[\\/][Ss]cripts[\\/][^\\/]+$")
        if dir then
            return dir .. "\\"
        end
    end
    for _, d in ipairs({ "ue4ss\\Mods\\Stalker2Bench\\", "Mods\\Stalker2Bench\\" }) do
        local f = io.open(d .. "enabled.txt", "rb")
        if f then
            f:close()
            return d
        end
    end
    return "ue4ss\\Mods\\Stalker2Bench\\"
end

local MOD_DIR = resolveModDir()
local CONFIG_PATH = MOD_DIR .. "bench_config.txt"
local STATE_PATH = MOD_DIR .. "bench_state.txt"

local cfg = {
    warmup = 120.0,
    sweep_cycles = 60,
    sweep_sec = 30.0,
    run_cycles = 30,
    run_leg_sec = 15.0,
    run_rest_sec = 12.5,
    run_turn_sec = 2.5,
}

local phase = "idle" -- "idle" | "armed" | "running"
local mode = "none"  -- "none" | "sweep" | "run"
local activePc = nil
local basePitch = 0.0
local baseYaw = 0.0
local baseRoll = 0.0
local armedAt = 0.0
local runStartTime = 0.0
local totalDur = 0.0
local nextWarmupAnnounce = 0.0
local loopStarted = false
local stateSeq = 0

local function log(msg)
    print(string.format("[Stalker2Bench] %s\n", msg))
end

local function readInitialSeq()
    local f = io.open(STATE_PATH, "r")
    if not f then return 0 end
    local text = f:read("*a") or ""
    f:close()
    local n = tonumber(text:match("seq=(%d+)"))
    return n or 0
end

stateSeq = readInitialSeq()

local function loadBenchConfig()
    local loaded = {
        warmup = 120.0,
        sweep_cycles = 60,
        sweep_sec = 30.0,
        run_cycles = 30,
        run_leg_sec = 15.0,
        run_rest_sec = 12.5,
        run_turn_sec = 2.5,
    }
    local f = io.open(CONFIG_PATH, "r")
    if f then
        for line in f:lines() do
            local k, v = line:match("^%s*([%w_]+)%s*=%s*([%d%.%-]+)%s*$")
            if k and v then
                local num = tonumber(v)
                if num and loaded[k] ~= nil then
                    loaded[k] = num
                end
            end
        end
        f:close()
    else
        log("WARNING: config not found at " .. CONFIG_PATH .. ", using defaults")
    end
    loaded.warmup = math.max(0.0, loaded.warmup)
    loaded.sweep_cycles = math.max(1, math.floor(loaded.sweep_cycles + 0.5))
    loaded.sweep_sec = math.max(1.0, loaded.sweep_sec)
    loaded.run_cycles = math.max(1, math.floor(loaded.run_cycles + 0.5))
    loaded.run_leg_sec = math.max(1.0, loaded.run_leg_sec)
    loaded.run_rest_sec = math.max(0.0, loaded.run_rest_sec)
    loaded.run_turn_sec = math.max(0.1, loaded.run_turn_sec)
    cfg = loaded
end

local function writeState(stateName)
    stateSeq = stateSeq + 1
    local cycles = (mode == "run") and cfg.run_cycles or cfg.sweep_cycles
    local line = string.format(
        "seq=%d state=%s mode=%s warmup=%.2f duration=%.2f cycles=%d leg_sec=%.2f rest_sec=%.2f turn_sec=%.2f\n",
        stateSeq, stateName, mode, cfg.warmup, totalDur, cycles, cfg.run_leg_sec, cfg.run_rest_sec, cfg.run_turn_sec
    )
    local f = io.open(STATE_PATH, "w")
    if f then
        f:write(line)
        f:flush()
        f:close()
    else
        log("WARNING: failed to write " .. STATE_PATH)
    end
end

local function normalizeYaw(yaw)
    local y = yaw % 360.0
    if y > 180.0 then y = y - 360.0 end
    if y < -180.0 then y = y + 360.0 end
    return y
end

local function getValidPc()
    local okPc, pc = pcall(UEHelpers.GetPlayerController)
    if not okPc or not pc then return nil end
    local okValid, valid = pcall(function() return pc:IsValid() end)
    if not okValid or not valid then return nil end
    return pc
end

local function restoreCamera(pc)
    if not pc then return end
    pcall(function()
        if pc:IsValid() then
            pc:SetControlRotation({
                Pitch = basePitch,
                Yaw = normalizeYaw(baseYaw),
                Roll = baseRoll,
            })
        end
    end)
end

local function stopRun(stateName, reason, restoreRot)
    if phase == "idle" then return end
    local prevPc = activePc
    phase = "idle"
    activePc = nil
    if restoreRot then
        restoreCamera(prevPc)
    end
    writeState(stateName)
    mode = "none"
    log(reason)
end

local function onTick()
    if phase == "idle" then
        return false
    end

    if phase == "armed" then
        local remain = cfg.warmup - (os.clock() - armedAt)
        if remain > 0.0 then
            if remain <= nextWarmupAnnounce and nextWarmupAnnounce > 0.0 then
                log(string.format("Warmup %s: %.0fs remaining...", mode, math.ceil(remain)))
                if nextWarmupAnnounce > 30.0 then
                    nextWarmupAnnounce = nextWarmupAnnounce - 30.0
                elseif nextWarmupAnnounce > 10.0 then
                    nextWarmupAnnounce = 10.0
                else
                    nextWarmupAnnounce = 0.0
                end
            end
            return false
        end

        local pc = getValidPc()
        if not pc then
            stopRun("ABORTED", "ABORTED: PlayerController invalid after warmup", false)
            return false
        end
        local okRot, rot = pcall(function() return pc:GetControlRotation() end)
        if not okRot or not rot then
            stopRun("ABORTED", "ABORTED: GetControlRotation failed after warmup", false)
            return false
        end

        basePitch = rot.Pitch or 0.0
        baseYaw = rot.Yaw or 0.0
        baseRoll = rot.Roll or 0.0
        activePc = pc
        runStartTime = os.clock()
        phase = "running"
        writeState("RUNNING")
        log(string.format("RUNNING %s (duration=%.1fs, baseYaw=%.2f, basePitch=%.2f)", mode, totalDur, baseYaw, basePitch))
        return false
    end

    -- phase == "running"
    if not activePc then
        stopRun("ABORTED", "ABORTED: PlayerController nil", false)
        return false
    end

    local okValid, isValid = pcall(function() return activePc:IsValid() end)
    if not okValid or not isValid then
        stopRun("ABORTED", "ABORTED: PlayerController became invalid", false)
        return false
    end

    local elapsed = os.clock() - runStartTime
    if elapsed >= totalDur then
        stopRun("DONE", string.format("DONE %s (elapsed=%.2fs)", mode, elapsed), true)
        return false
    end

    local targetYaw = baseYaw
    if mode == "sweep" then
        targetYaw = normalizeYaw(baseYaw + (elapsed / cfg.sweep_sec) * 360.0)
    elseif mode == "run" then
        local moveAndRest = cfg.run_leg_sec + cfg.run_rest_sec
        local slotSec = moveAndRest + cfg.run_turn_sec
        local legIdx = math.floor(elapsed / slotSec)
        local inSlot = elapsed - legIdx * slotSec
        local legStartYaw = ((legIdx % 2) == 0) and baseYaw or (baseYaw + 180.0)
        if inSlot < moveAndRest then
            targetYaw = normalizeYaw(legStartYaw)
        else
            local t = math.min(1.0, (inSlot - moveAndRest) / math.max(0.05, cfg.run_turn_sec))
            targetYaw = normalizeYaw(legStartYaw + t * 180.0)
        end
    end

    local okSet, errSet = pcall(function()
        activePc:SetControlRotation({
            Pitch = basePitch,
            Yaw = targetYaw,
            Roll = baseRoll,
        })
    end)
    if not okSet then
        stopRun("ABORTED", "ERROR in SetControlRotation: " .. tostring(errSet), false)
    end
    return false
end

local function ensureLoop()
    if loopStarted then return end
    loopStarted = true
    if rawget(_G, "LoopInGameThreadWithDelay") ~= nil then
        LoopInGameThreadWithDelay(STEP_MS, onTick)
    else
        log("WARNING: LoopInGameThreadWithDelay unavailable")
    end
end

local function startAutoMode(newMode)
    log("Hotkey triggered for mode=" .. newMode .. " (current phase=" .. phase .. ")")
    if phase ~= "idle" then
        stopRun("ABORTED", "ABORTED by user hotkey (" .. newMode .. ")", phase == "running")
        return
    end

    local pc = getValidPc()
    if not pc then
        log("SKIPPED: GetPlayerController failed / not in game")
        return
    end

    loadBenchConfig()
    mode = newMode
    if mode == "sweep" then
        totalDur = cfg.sweep_cycles * cfg.sweep_sec
    else
        totalDur = (cfg.run_cycles * 2) * (cfg.run_leg_sec + cfg.run_rest_sec + cfg.run_turn_sec)
    end

    armedAt = os.clock()
    if cfg.warmup > 30.0 then
        nextWarmupAnnounce = cfg.warmup - 30.0
    elseif cfg.warmup > 10.0 then
        nextWarmupAnnounce = 10.0
    else
        nextWarmupAnnounce = 0.0
    end
    phase = "armed"
    ensureLoop()
    writeState("ARMED")
    log(string.format("ARMED %s: %.0fs warmup -> %.0fs capture (%d cycles). Press F12 to cancel.",
        mode, cfg.warmup, totalDur, (mode == "run") and cfg.run_cycles or cfg.sweep_cycles))
end

local function bindKey(keyName, fn)
    local k = Key and Key[keyName]
    if k ~= nil then
        RegisterKeyBind(k, function()
            ExecuteInGameThread(fn)
        end)
    else
        log("WARNING: Key." .. keyName .. " unavailable in UE4SS")
    end
end

bindKey("F9", function() startAutoMode("sweep") end)
bindKey("F10", function() startAutoMode("run") end)
bindKey("F12", function()
    log("Hotkey F12 pressed (phase=" .. phase .. ")")
    if phase ~= "idle" then
        stopRun("ABORTED", "ABORTED by F12", phase == "running")
    end
end)

ensureLoop()
log("Loaded (F9=60x360 sweep, F10=30x60s run+rest+180 turn, F12=abort; dir: " .. MOD_DIR .. ")")

-- Run only in an isolated REAPER profile with the desired VST3 on its scan path.
local out = os.getenv('SHOOTER_SMOKE_DIR')
if not out then return end
local function record(text)
  local file = assert(io.open(out .. '/reaper-smoke.txt', 'w'))
  file:write(text, '\n')
  file:close()
end
reaper.InsertTrackAtIndex(0, false)
local track = reaper.GetTrack(0, 0)
local fx = reaper.TrackFX_AddByName(track, 'Shooter Kit', false, -1)
if fx < 0 then record('FAIL: Shooter Kit not found'); return end
local _, name = reaper.TrackFX_GetFXName(track, fx, '')
local _, ident = reaper.TrackFX_GetNamedConfigParm(track, fx, 'fx_ident')
reaper.TrackFX_Show(track, fx, 3)
local function wait()
  if reaper.TrackFX_GetFloatingWindow(track, fx) then
    record('OPEN: ' .. name .. '\nIDENT: ' .. (ident or ''))
  else
    reaper.defer(wait)
  end
end
wait()

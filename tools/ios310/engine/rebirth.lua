local function cancelBRSetup(match,field)
 if match.started or match.phase~='loading' then return end
 if match.cancel() then
  match.ruleStatus='failed-'..field
  if offline() then
   pcall(function() native(Engine,'b81a5136c5503e4')('xstopprivatematchlobby',0) end)
  end
 end
end
-- Check again after the party has published its recipe. Only repair the
-- requested BR fields, once, before handing control to the native match.
local function verifyBRRules(match,get,set)
 if match.mode~='br' or match.started or match.phase~='loading' or not offline()
  or type(match.brRules)~='table' or #match.brRules==0 then return false,'state' end
 local changes=0
 for _,pair in ipairs(match.brRules) do
  local field,want=pair[1],pair[2]
  local ok,actual=pcall(get,'commonOption',field)
  if not ok or actual==nil then return false,field end
  if actual~=want then
   if not pcall(set,'commonOption',field,want) then return false,field end
   ok,actual=pcall(get,'commonOption',field)
   if not ok or actual~=want then return false,field end
   changes=changes+1
  end
 end
 return true,changes
end
-- The offline playlist does not initialize the deployment and extraction
-- options. Keep cash and shops while leaving unavailable pickups disabled.
local function setupRebirth(match)
 local large=match.map=='mp_mgl_verdansk'
 if (not large and match.map~='mp_mgl_escape4') or match.mode~='br' or not offline() then return end
 if islandDefaults and islandDefaults(match.map)=='refresh' then
  pcall(function()
   native(Dvar,'e3cb005036e0c0f')('#x32f5821f46995d1e2',large and 'ac130_v0' or 'chopper')
   native(Dvar,'2414681ecab880f')('#x30c4a4576c5ca4960',large and 1 or 0)
  end)
 end
 match.localBR=large and 'verdansk' or 'rebirth'
end
local function playing()
 if not CONDITIONS or type(CONDITIONS.InGame)~='function' then return false end
 local ok,yes=pcall(CONDITIONS.InGame)
 return ok and yes and true or false
end

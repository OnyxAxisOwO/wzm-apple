-- Fixed local menu for 3.10.0. The only parameter is a data snapshot passed
-- as a Lua string. It is never a function or source text.
local input,openLocalStage,training,displayTarget,islandDefaults,prepareMatchPool,resolveMapName=...
local WZM_CFG={
 tier_base=1,tier=1,
 last_map='mp_mgl_slaughterhouse',saved_mode='war',saved_squad=2,
 team_side=0,
 lab_bots_mp=11,lab_bots_rebirth=31,lab_bots_verdansk=31,game_fov=-1,game_visual_quality=-1,
 game_shadow_quality=-1,game_aa=-1,ios_native=1
}
local limits={
 team_side={0,1},menu_bg={0,1},map_detail_dl={0,1},lab_section={1,2},saved_squad={1,4},
 lab_bots_mp={0,11},lab_bots_rebirth={1,64},lab_bots_verdansk={1,31},lab_bots_allies={0,5},lab_bots_opponents={0,6},
 lab_bot_diff_allies={0,5},lab_bot_diff_opponents={0,5},lab_br_difficulty={0,4},lab_br_resurgence={0,2},
 game_visual_quality={-1,5},game_shadow_quality={-1,2},game_aa={-1,1},
 calling_card={0,2147483647},emblem={0,2147483647},game_fov={60,120},
 rule_time={-1,1800},rule_score={-1,300},rule_wins={-1,10},rule_lives={-1,10},rule_health={-1,1000},
 rule_respawn={-1,10},rule_ff={-1,3},rule_hardcore={-1,1},rule_headshots={-1,1},rule_killstreaks={-1,1},
 rule_perks={-1,1},rule_killcam={-1,1},rule_radar={-1,1}
}
for _,key in ipairs({'matches','wins','losses','kills','deaths','assists','score','time','best'}) do
 limits['stat_'..key]={0,2147483647}
end
local maps={mp_mgl_hardhat=true,mp_mgl_rust=true,mp_mgl_slaughterhouse=true,mp_mgl_crash2=true,mp_mgl_escape4=true,mp_mgl_verdansk=true}
local modes={war=true,dom=true,koth=true,conf=true,dm=true,sd=true,gun=true,infect=true,
 arena=true,ctf=true,grind=true,hq=true,control=true}
local saved,items,ordered={},{},{}
local pending=false
local function setting(k,v)
 if k=='cur_map' then k='last_map' end
 if k=='last_map' then if not maps[v] then return end
 elseif k=='saved_mode' then if not modes[v] then return end
 else
  local range=limits[k]
  v=tonumber(v)
  if not range or not v or v%1~=0 then return end
  if (v<range[1] or v>range[2]) and not (k=='game_fov' and v==-1) then return end
 end
 WZM_CFG[k]=v
 if k=='menu_bg' then WZM_CFG.menu_bg_scene=1-v end
 if saved[k]~=v then saved[k]=v;pending=true end
end
local function encode(v)
 if v==nil then return '-' end
 if type(v)=='boolean' then return v and 't' or 'f' end
 if type(v)=='number' and v==v and math.abs(v)<1e18 then return 'n'..tostring(v) end
 if type(v)=='string' and #v<=384 then
  return 's'..v:gsub('[^%w_%-%.]',function(c) return string.format('%%%02X',string.byte(c)) end)
 end
end
local function decode(v)
 if v=='t' then return true end
 if v=='f' then return false end
 if v:sub(1,1)=='n' then return tonumber(v:sub(2)) end
 if v:sub(1,1)=='s' then return (v:sub(2):gsub('%%(%x%x)',function(x) return string.char(tonumber(x,16)) end)) end
end
local function eligibleEquipment(info)
 if type(info.group)~='number' or info.group%1~=0 or info.group<0 or info.group>32 then return false end
 if info.mode~=nil and type(info.mode)~='string' and type(info.mode)~='number' then return false end
 if #info.path==0 or #info.path>20 then return false end
 for _,part in ipairs(info.path) do
  if type(part)=='string' then
   if not part:match('^[%w_%.%-]+$') or #part>128 or part:sub(1,2)=='__' then return false end
  elseif type(part)~='number' or part<0 or part>65535 or part%1~=0 then return false end
 end
 local groups=CoD and CoD.StatsGroup
 if not groups then return false end
 if info.group==groups.NonGame then
  local k=tostring(info.path[1]):lower()
  return k:find('operator') or k:find('loadout') or k:find('customization') or k:find('weapon')
 end
 return info.group==groups.PrivateLoadouts or info.group==groups.WZPrivateLoadouts
     or info.group==groups.RankedLoadouts or info.group==groups.WZRankedLoadouts
end
local function typedValue(info,value)
 if info.path[#info.path]=='skin' and type(value)=='string' and value:match('^%d+$') then return tonumber(value) end
 return value
end
local function saveEquipment(info,value)
 value=typedValue(info,value)
 if value==nil or not eligibleEquipment(info) then return end
 local v=encode(value)
 local m=encode(info.mode)
 if not v or not m then return end
 local t={tostring(info.group),m}
 for _,part in ipairs(info.path) do t[#t+1]=encode(part) end
 local key=table.concat(t,'|')
 if not items[key] then
  if #ordered>=3072 then return end
  ordered[#ordered+1]=key
 end
 if v~=items[key] then items[key]=v;pending=true end
end
local function restore()
 if type(input)~='string' or input:sub(1,5)~='LP01\n' then return end
 local ops={}
 for line in input:gmatch('[^\n]+') do
  local k,v=line:match('^C ([%w_]+)=(%S+)$')
  if k then setting(k,v)
  elseif line:sub(1,2)=='E ' and #line<4096 and #ops<3072 then
   local t={}
   for part in line:sub(3):gmatch('[^|]+') do t[#t+1]=part end
   if #t>=4 and #t<=23 then
    local op={group=tonumber(t[1]),mode=decode(t[2]),path={},value=decode(t[#t])}
    for i=3,#t-1 do op.path[i-2]=decode(t[i]) end
    if #op.path==#t-3 and op.value~=nil and eligibleEquipment(op) then
     op.value=typedValue(op,op.value)
     saveEquipment(op,op.value)
     ops[#ops+1]=op
    end
   end
  end
 end
 rawset(_G,'ProjectWZMSavedEquipment',ops)
 pending=false
end
local function snapshot()
 local out={'LP01'}
 for k,v in pairs(saved) do out[#out+1]='C '..k..'='..tostring(v) end
 for _,key in ipairs(ordered) do out[#out+1]='E '..key..'|'..items[key] end
 return table.concat(out,'\n')..'\n'
end


local root=LUI and LUI.primaryRoot
if not root or not LUI.FlowManager then return 'wait' end
local function topMenu()
 local flow=LUI.FlowManager.GetFlowManager(root)
 return flow and LUI.FlowManager.GetStackTop(flow)
end
local ui=topMenu()
-- Rebirth may go directly into free fall with no loadout menu on top.
-- Wait for the real in-game indication instead of waiting for the player
-- to open the pause menu before binding the local HUD.
if not ui or not ui.name then
 local ok,yes=pcall(function() return CONDITIONS.InGame() end)
 if not ok or not yes then return 'wait' end
elseif ui.name=='splash_screens' or ui.name=='CDNInstallMenu' then return 'wait' end
local state={text='queued',ready=false,frames=0}
local function native(t,h)
 for k,v in pairs(t or {}) do if tostring(k):find(h,1,true) then return v end end
 error('missing native')
end
local function offline()
 return native(Engine,'dabaa414ed6aabd')(0)==CoD.StatsSource.OFFLINE
end
-- @shared-menus@
local function tick()
 local top=topMenu()
 local name=top and top.name
 if name=='splash_screens' or name=='CDNInstallMenu' then return 'wait' end
 installLabels()
 if not state.restored then
  if not CoD or not CoD.StatsGroup then return 'wait' end
  restore()
  input=nil
  state.restored=true
 end
 if state.forceEnter and name=='WaitPopup' then
  state.forceEnter=false
  pcall(LUI.FlowManager.RequestLeaveMenuByName,'WaitPopup',true)
 end
 if name~='MainMenuMobile' and (not state.ready or playing()) then
  if playing() then
   state.forceEnter=false
   -- Match setup replaces the engine's controller profile. Run the same manual
   -- fire setup here, too. Preserve the stock touch HUD and equipment selector.
   local ok=pcall(drive)
   pcall(statTick)
   if displayTarget then displayTarget() end
   state.inMatch=true
   manualFire(true)
   matchFrameRate()
   if training and not state.practice then
    state.practice=true
    root:Wait(80).onComplete=runDrills
   end
   state.refresh=false
   local firing='?'
   pcall(function() firing=tostring(native(Engine,'7b17d94988fd5d0')('AutoFireAllowsManualFire')) end)
   return 'ui='..tostring(name)..' game=1 manual='..firing..' fire='..tostring(state.fireMode or '-')..' melee='..(state.melee or '-')
    ..' controls='..tostring(ok)..' played='..tostring(saved.stat_matches or 0)..' exec='..(state.finisher or '-')..' cap='..tostring(state.cap or '-')
  end
  if training then pcall(training) end
  return 'ui='..tostring(name)
 end
 state.inMatch=false
 state.liveVersion=nil
 if training then pcall(training) end
 settingsStep(top)
 local result=drive()
 local lab=rawget(_G,'ProjectWZMLocalCustomization')
 local match=rawget(_G,'ProjectWZMMatchStart')
 if not lab or not lab.autoReady then return tostring(result) end
 if state.forceEnter then
  state.forceEnter=false
  if match and match.phase=='hosting' then
   match.phase='create'
  elseif match and match.phase=='loading' and match.started and offline() then
   pcall(function() MP_COMMON.StartPrivateMatch(0) end)
   pcall(function() native(Engine,'b81a5136c5503e4')('xpartygo',0) end)
  end
 end
 if match and match.button and match.phase=='idle' and name=='MainMenuMobile' and not offline() then ProjectWZMSetLocalMode() end
 if match and type(result)=='string' and result:find('local-create-match-lobby:',1,true)==1 then
  if not offline() then match.cancel();return 'offline profile required' end
  if prepareMatchPool then pcall(prepareMatchPool,lab.selectedMap) end
  pcall(prepareFinisher,isBattleRoyale(lab.selectedMap))
  local run=native(Engine,'b81a5136c5503e4')
  run('xstartprivateparty',0)
  run('xstartlobby',0)
 end
 if not state.ready then
  if not lab.selectedMap or not match or not match.button then return 'binding' end
  state.ready=true
 end
 if name=='MainMenuMobile' then
  state.frames=state.frames+1
  if state.refresh and match.phase=='idle' then
   state.refresh=false
   if lab.mapOverlay then lab.mapOverlay:RemoveFromParent();lab.mapOverlay=nil end
   lab.titleKey=nil
   lab.lastVisibleMenu=nil
   lab.pendingPreviewRefresh=true
   state.applied=nil
   if DataSources.frontEnd.frontend3D.isSceneRenderable:GetValue(0) then
    pcall(FrontEndScene.EnableStreaming)
    pcall(FrontEndScene.SetGameModeLobbyScene)
   else state.frames=15 end
   updateChoices(lab)
  end
  showHub(top.menu,lab,match)
  pcall(showLocalName,top.menu)
  if not state.cleaned and state.controls and state.controls.returning==1 and match.phase=='idle'
     and offline() and not CONDITIONS.InGame() then
   state.cleaned=true
   native(Engine,'b81a5136c5503e4')('xstopprivatematchlobby',0)
   lab.titleKey=nil
  end
  if openLocalStage and state.frames>=27 and state.frames<=120 and match.phase=='idle' and not lab.mapOverlay and offline()
     and CONDITIONS.IsFrontendSceneEnabled() and not CONDITIONS.InGame()
     and (tonumber(Lobby.GetCurrentNumLobbyMembers(0)) or 0)<=1 then
   openLocalStage()
  end
  if state.frames>=3 and match.phase=="idle" then
   applyVideo(name)
   manualFire(false)
   if displayTarget and DataSources.frontEnd.frontend3D.isSceneRenderable:GetValue(0) then displayTarget() end
  end
 else
  state.frames=0
  if name=='MobileCustomizationHub' then
   if state.refresh then
    state.refresh=false
    top.menu._localGrid=nil
    lab.pendingPreviewRefresh=true
   end
   bindGear(top.menu)
  end
 end
 local scene=DataSources.frontEnd.frontend3D.isSceneRenderable:GetValue(0)
 local n=0
 if match and match.phase~='idle' then pcall(function() n=Lobby.GetCurrentNumLobbyMembers(0) end) end
 return 'ui='..tostring(name)..' scene='..tostring(scene)..' bind='..tostring(state.widget or 'native')..' match='..tostring(match and match.phase)
  ..' map='..tostring(lab.selectedMap)..' mode='..(isBattleRoyale(lab.selectedMap) and
      (lab.brResurgence==2 and 'rumble' or lab.brResurgence==1 and 'resurgence' or 'br') or tostring(lab.mpMode))..' members='..tostring(n)
  ..(match and match.localBR and ' br='..match.localBR or '')..(match and match.ruleStatus and ' rules='..match.ruleStatus or '')
  ..' picker='..(lab.mapOverlay and '1' or '0')
  ..' settings='..tostring(state.pageStatus or '-')..' video='..tostring(state.video or '')..' fire='..tostring(state.fireMode or '-')..' '..tostring(lab.persistenceProbe or '')
end
local function sync(options,displayName,localMatch)
 state.localHost=localMatch=='1'
 if type(displayName)=="string" and #displayName>0 and #displayName<=128 then state.displayName=displayName end
 if options and options~=state.options then
  local rev,fps,preset,full,training,speed,returning,reload,counted,force=options:match('^(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),(%d+),?(%d*),?(%d*)$')
  if rev then
   if state.options and state.reload~=tonumber(reload) then state.refresh=true end
   local fnum=tonumber(force) or 0
   if state.forceSeq~=nil and fnum>state.forceSeq then state.forceEnter=true end
   state.forceSeq=fnum
   state.reload=tonumber(reload)
   state.options=options
   state.controls={version=tonumber(rev),fps=tonumber(fps),quality=tonumber(preset),full=tonumber(full),training=tonumber(training),speed=tonumber(speed),returning=tonumber(returning),counted=tonumber(counted) or 0}
  end
 end
 if not LUI or LUI.primaryRoot~=root then return 'reset' end
 if pending and (state.ready or state.inMatch) then
  local data=snapshot()
  pending=false
  return state.text..'\n'..data
 end
 return state.text
end
rawset(_G,'LocalPlay310Sync',sync)
local function step()
 if not LUI or LUI.primaryRoot~=root or rawget(_G,'LocalPlay310Sync')~=sync then return end
 local ok,s=pcall(tick)
 if not ok then
  local text=tostring(s):gsub('[\r\n]',' '):sub(-144)
  state.text='menu error '..text
  state.errors=(state.errors or 0)+1
 else
  state.text=s
  state.errors=0
 end
 if state.errors<8 then root:Wait(state.errors>0 and 750 or (state.ready and 200 or 350)).onComplete=step end
end
root:Wait(100).onComplete=step
return sync()

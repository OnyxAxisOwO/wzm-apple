-- Bind the native loadout rows to the offline profile without requiring
-- the optional model preview to have been created already.
local function bindGear(m)
 local grid=m.LoadoutSelectButtons
 if not grid or not grid.FrontendLoadoutSetupGridItems or not offline() then return end
 if DataSources.frontEnd.frontend3D.isWeaponSetupInitialized:GetValue(0) then return end
 local data=LUI.FlowManager.GetScopedData(m)
 local index=data and data.selectedLoadoutIndex
 local key=tostring(index)..':'..tostring(m._dropdownData and m._dropdownData.GAME_MODE)
 if m._localGrid==key then return end
 m._localGrid=key
 local _,setup=debug.getupvalue(grid.FrontendLoadoutSetupGridItems,1)
 if type(setup)~='function' or debug.getinfo(setup,'S').linedefined~=93 then return end
 local model,icon=WEAPON.GetWeaponModelName,WEAPON.UpdateWeaponRenderIcon
 local disabled=GUNSMITH.MobileIsDisabledForWeaponRef
 WEAPON.GetWeaponModelName=function(...)
  local ok,x=pcall(model,...);if ok then return x end;return ''
 end
 WEAPON.UpdateWeaponRenderIcon=function(...)
  local ok,x=pcall(icon,...);if ok then return x end
 end
 GUNSMITH.MobileIsDisabledForWeaponRef=function(...)
  local ok,x=pcall(disabled,...);if ok then return x end;return true
 end
 local ok,err=pcall(setup,grid,0,nil)
 GUNSMITH.MobileIsDisabledForWeaponRef=disabled
 WEAPON.GetWeaponModelName=model
 WEAPON.UpdateWeaponRenderIcon=icon
 if not ok then state.widget=tostring(err):sub(-95) else state.widget='gear' end
end
local function showHub(menu,lab,match)
 if menu.PleaseWait then menu.PleaseWait:SetAlpha(0) end
 local hub=menu.MobileMainHubLayout
 local panel=hub and hub.MobilePlayPanel
 if not panel then return end
 for _,w in pairs({hub,panel,hub.MobileMainHubBottomLeftMenuStack,hub.HeaderLeft,hub.HeaderRight,panel.MobilePlayButton,panel.MobileGameModeSelected}) do
  if w then
   w:SetAlpha(1)
   if not w._localTouch and w.SetHandleTouchTree then w:SetHandleTouchTree(true);w._localTouch=true end
  end
 end
 -- The generated mobile hub includes social widgets that expect a public
 -- squad. Leave the mode card and use its private button for the local teams.
 local function hide(e)
  if not e then return end
  e:SetAlpha(0)
  if not e._localHidden then
   if e.SetHandleTouchTree then e:SetHandleTouchTree(false) end
   if e.SetHandleMouseTree then e:SetHandleMouseTree(false) end
   e._localHidden=true
  end
 end
 hide(panel.MobilePartyWidget)
 hide(panel.MobileLPPlayerInfo)
 hide(panel.MobileMainHubCarousel)
 local private=panel.MobilePrivateMatchLobbyButton
 if private then
  hide(private.MobilePrivateMatchInformationPanel)
  label(private,'Label','人机设置')
  label(private,'InfoLabel','人数与难度')
 end
 local btn=panel.MobilePlayButton
 if btn and match then
  local phase=match.phase
  local detail=phase=='idle' and '本地人机对局' or (phase=='loading' and '正在载入地图' or '正在创建对局')
  if phase=='idle' and match.ruleStatus and match.ruleStatus:find('^failed%-') then
   detail='比赛规则未就绪，请重试'
  end
  if phase=='idle' then btn:SetButtonDisabled(false) end
  label(btn,'Label',phase=='idle' and '开始游戏' or '准备中')
  label(btn,'InfoLabel',detail)
 end
 -- Allow the resource tab to reopen after a brief trip to the gear page.
 -- The native pack query runs only on explicit entry from this lobby.
 lab.resourcesReady=lab.resourcesReady or state.frames>=30
end
local function statTick()
 local inGame=DataSources.inGame
 local mp=inGame and inGame.MP
 if not mp or not mp.match then return end
 local stats=state.combat
 if not stats then
  stats={start=os.time(),step=0,base={}}
  state.combat=stats
  for _,k in ipairs({'matches','wins','losses','kills','deaths','assists','score','time','best'})do
   stats.base[k]=WZM_CFG['stat_'..k] or 0
  end
 end
 stats.step=stats.step+1
 if stats.step<40 or stats.final then return end
 local over=mp.match.matchOver:GetValue(0)
 local friends,opponents=mp.match.teamScoreFriendly:GetValue(0),mp.match.teamScoreEnemy:GetValue(0)
 local b=stats.base
 stats.over=over==true
 if over==false and stats.step%5==1 then
  local teams=tonumber(inGame.player.activeTeamCount:GetValue(0))
  if not teams or teams<1 then return end
  for side=0,math.min(teams,64) do
   for rank=1,24 do
    local ok,row=pcall(GameX.GetPlayerScoreInfoAtRankForGameMode,side,rank,0)
    if not ok or type(row)~='table' then break end
    local name=tostring(row.name):lower()
    if row.isLocalPlayer==true or name=='iosuser' or name:find('^iosuser%(') then
     stats.found=true
     local changed=false
     if tonumber(row.kills) and tonumber(row.deaths) then
      if stats.kills~=tonumber(row.kills) or stats.deaths~=tonumber(row.deaths) then changed=true end
      stats.kills=tonumber(row.kills)
      stats.deaths=tonumber(row.deaths)
     end
     local now=os.time()
     local elapsed=math.max(0,now-stats.start)
     local flush=not stats.flushed or (now-stats.flushed)>=30 or (changed and (now-stats.flushed)>=10)
     if flush then
      stats.flushed=now
      for _,k in ipairs({'kills','deaths','assists','score'})do
       local v=math.max(0,math.floor(tonumber(row[k]) or 0))
       setting('stat_'..k,b[k]+v)
       if k=='kills' then setting('stat_best',math.max(b.best,v)) end
      end
      if not stats.counted and not (state.controls and state.controls.counted==1) then
       stats.counted=true
       setting('stat_matches',b.matches+1)
      end
      setting('stat_time',b.time+elapsed)
     end
     return
    end
   end
  end
 elseif over==true and stats.found then
  stats.final=true
  setting('stat_time',b.time+math.max(0,os.time()-stats.start))
  if friends and opponents and friends~=opponents then
   local k=friends>opponents and 'wins' or 'losses'
   setting('stat_'..k,b[k]+1)
  end
 end
end

-- Use the native iOS dropdown actions so the game's own dependency and
-- profile updates run. UI callbacks only run from the primary root timer.
-- 202409120 has two independent preferences. Allowing the fire button
-- during automatic fire does not switch the shoot mode to manual.
local function selectFireOption(options,key,desired)
 local opt=options and options[key]
 if not opt or not opt.value or not opt.action or not opt.labels then return end
 local valid,labels=pcall(opt.labels,opt,0)
 if not valid or type(labels)~='table' or #labels~=4 or not labels[desired] then return end
 local ok,value=pcall(opt.value,opt,0)
 if not ok or not tonumber(value) then return end
 if tonumber(value)~=desired then
  if not pcall(opt.action,opt,0,desired) then return end
  ok,value=pcall(opt.value,opt,0)
 end
 return ok and tonumber(value) or nil
end
-- Quick melee is a separate boolean in the live controller profile. Its
-- toggle is not always present in the front-end options table.
local function manualMelee(options)
 local o=options and options.AutoMeleeMobile
 if not o or o.profileOption~='autoMeleeTouch' or o.type~='ToggleButton' or not OPTIONS then return '-' end
 local ok,manual=pcall(function()
  local read=OPTIONS.GetOptionDvarOrProfileDataGetter(o)
  if read(0)==true then
   -- Same native option callback used by the shared local settings code.
   local wrapper=OPTIONS.GetOptionDvarOrProfileDataSetter(o)
   local _,apply=debug.getupvalue(wrapper,1)
   if type(apply)~='function' then return false end
   apply(o,0,false)
  end
  return read(0)==false
 end)
 return ok and manual and 'manual' or 'unknown'
end
local function manualFire(live)
 if live then
  if not state.localHost or not state.inMatch then return end
 elseif not state.ready or not offline() then return end
 local phase=live and 'match' or 'lobby'
 if state.firePhase~=phase then state.firePhase=phase;state.fireTick=0 end
 if state.fireTick>=20 then return end
 state.fireTick=state.fireTick+1
 if state.fireTick~=1 and state.fireTick~=6 and state.fireTick~=20 then return end
 local options=OPTIONS_DATA_GENERATED and OPTIONS_DATA_GENERATED.options
 state.melee=manualMelee(options)
 local objects=selectFireOption(options,'AutoFireOnObjectsMobile',4)
 local mode=selectFireOption(options,'AutoFireMobile',3)
 state.fireMode=tostring(mode or '-')..'/'..tostring(objects or '-')
end
local function frameRateOption(options,fps)
 local opt=options and options.MobileFrameRateCap
 if not opt or not opt.value or not opt.labels then return end
 local valid,labels=pcall(opt.labels,opt,0)
 if not valid or type(labels)~='table' or #labels<1 then return end
 local desired=fps==0 and #labels or math.min(#labels,fps<=30 and 1 or fps<=60 and 2 or fps<120 and 3 or 4)
 if not labels[desired] then return end
 local ok,x=pcall(opt.value,opt,0)
 if not ok or not tonumber(x) then return end
 if tonumber(x)~=desired and opt.action then
  local changed=pcall(opt.action,opt,0,desired)
  if changed then ok,x=pcall(opt.value,opt,0) end
 end
 return ok and tonumber(x) or nil
end
local function matchFrameRate()
 local cfg=state.controls
 if not cfg or not state.inMatch or not state.localHost then return end
 if state.liveVersion~=cfg.version then
  state.liveVersion=cfg.version
  state.capTick=0
  state.cap=nil
 end
 if state.capTick>=15 then return end
 state.capTick=state.capTick+1
 if state.capTick==1 or state.capTick==5 or state.capTick==15 then
  state.cap=frameRateOption(OPTIONS_DATA_GENERATED and OPTIONS_DATA_GENERATED.options,cfg.fps)
 end
end
local function applyVideo(name)
 local cfg=state.controls
 if not cfg or state.applied==cfg.version or name~='MainMenuMobile' then return end
 local options=OPTIONS_DATA_GENERATED and OPTIONS_DATA_GENERATED.options
 if not options then return end
 local q=math.max(0,math.min(cfg.quality,2))
 local status={}
 local function move(key,v)
  local opt=options[key]
  if not opt or not opt.value or not opt.action then return end
  -- Mobile dropdowns expose 1-based label arrays, sometimes shortened
  -- for the active device. Never send an index outside this array.
  if type(opt.labels)=='function' then
   local valid,labels=pcall(opt.labels,opt,0)
   if not valid or type(labels)~='table' or #labels<1 then return end
   if type(v)=='function' then v=v(#labels) end
   v=math.min(#labels,math.max(1,v))
   if not labels[v] then return end
  elseif type(v)=='function' then return end
  local ok,x=pcall(opt.value,opt,0)
  if ok and tonumber(x)~=v then
   local changed=pcall(opt.action,opt,0,v)
   if changed then ok,x=pcall(opt.value,opt,0) end
  end
  if ok then status[#status+1]=tostring(x) end
 end
 move('MobileVisualQuality',function(n) return q==2 and 1 or q==1 and math.ceil(n/2) or n end)
 move('MobileShadowQuality',q+1)
 move('MobileResolutionMode',cfg.full==1 and 3 or math.min(2,q+1))
 local cap=frameRateOption(options,cfg.fps)
 if cap then status[#status+1]=tostring(cap) end
 state.video=table.concat(status,'/')
 state.applied=cfg.version
end

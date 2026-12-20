-- Track local option requests only. Native pages handle their own controls,
-- saving and Back. No retries for account, store or other network features.
local settingPages={MobileSettingsControls='controls',MobileSettingsGraphics='graphics',
                    MobileSettingsAudio='audio'}
local function localLobby()
 local match=rawget(_G,'ProjectWZMMatchStart')
 local lab=rawget(_G,'ProjectWZMLocalCustomization')
 return state.ready and match and match.phase=='idle' and lab and not lab.mapOverlay
        and not CONDITIONS.InGame()
end
local function watchSettingsRequests()
 local flow=LUI.FlowManager
 if state.settingsHook or type(flow.RequestAddMenu)~='function' then return end
 local original=flow.RequestAddMenu
 -- A lobby rebuild may retain the FlowManager table. Keep just one wrapper.
 if flow.localSettingsWrapper==original then original=flow.localSettingsOriginal end
 state.settingsHook=original
 local function open(name,...)
  if settingPages[name] and localLobby() then
   local top=topMenu()
   if top and (top.name=='PanelView' or top.name=='MainMenuMobile' or top.name=='MobileSettingsHub') then
    state.openSettings={name=name,age=0,stable=0}
    state.pageStatus=settingPages[name]..'-requested'
    if not offline() then ProjectWZMSetLocalMode() end
   end
  elseif state.openSettings and name~="MainMenuMobile" and name~="PanelView" and name~="WaitPopup" then
   -- A new destination chosen by the player wins over the pending request.
   state.openSettings=nil
  end
  return original(name,...)
 end
 flow.localSettingsWrapper=open
 flow.localSettingsOriginal=original
 flow.RequestAddMenu=open
end
local function settingsStep(top)
 if not state.ready then return end
 watchSettingsRequests()
 local request=state.openSettings
 if not request then return end
 if not localLobby() then state.openSettings=nil;return end
 request.age=request.age+1
 local name=top and top.name
 if name==request.name and top.menu and not top.opening and top.onTop~=false then
  state.pageStatus=settingPages[name]..(request.retried and '-recovered' or '-open')
  state.openSettings=nil
  return
 end
 if request.age>=25 or (settingPages[name] and name~=request.name) then
  state.openSettings=nil
  state.pageStatus=settingPages[request.name]..'-not-open'
  return
 end
 if name~='MainMenuMobile' or not top.onTop or top.opening then
  request.stable=0
  return
 end
 request.stable=request.stable+1
 if request.stable<3 or request.retried then return end
 -- The native page failed before it became usable and the game returned
 -- to its home screen. Re-open once, after the lobby has settled.
 request.retried=true
 state.pageStatus=settingPages[request.name]..'-retry'
 if not offline() then ProjectWZMSetLocalMode() end
 if offline() then
  pcall(state.settingsHook,request.name,true,0,false,{})
 end
end

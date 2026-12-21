"""Assemble the fixed iOS script at build time. No script loader in the app's data directory."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
SHARED = HERE.parents[2] / "recomp_lab"


def once(s, old, new):
    if s.count(old) != 1:
        raise ValueError("Review iOS adaptation after menu source update: " + old[:76])
    return s.replace(old, new, 1)


def section(s, left, right, new):
    if s.count(left) != 1:
        raise ValueError("Menu marker changed: " + left)
    first = s.index(left)
    last = s.index(right, first + len(left))
    return s[:first] + new + s[last:]


def front_end(s):
    # The stock iOS lobby can be completely interactive while using the 2D background.
    s = once(s, 'if top.opening or not top.onTop or not DataSources.frontEnd.frontend3D.isSceneRenderable:GetValue(0)then',
             'if top.opening or not top.onTop then')
    s = section(s, 'if not rawget(_G,"ProjectWZMDvarWrites") then', '\nreset()\n', '')
    # Keep the shared, offline-only equipment monitor. A simple typed data file replaces the
    # desktop C bridge's JSON command stream. Nothing loaded from storage is executed as Lua.
    s = section(s, 'local function quote(s)', 'local track\ntrack=', 'local record = saveEquipment\n')
    s = once(s, 'if allowed[op.group] then', 'if allowed[op.group] and eligibleEquipment(op) then')
    s = section(s, 'store.drain=function()', 'lab.persistenceProbe=', 'store.drain=function() end\n')
    s = once(s, 'local record = saveEquipment', '''local function record(meta, value)
 if not store.restoring and allowed[meta.group] then saveEquipment(meta, value) end
end''')
    s = once(s, "lab.mpMode=lab.mpMode or 'war'", "lab.mpMode=lab.mpMode or WZM_CFG.saved_mode or 'war'")
    # The default player-card refresh in the weapon preview assumes a remote
    # card cache. The local actor uses the card held in its equipment profile.
    pc = '  for key,fn in pairs(rawget(_G,"Playercard") or {}) do'
    s = once(s, pc, """  lab.callingCard=WZM_CFG.calling_card
  lab.emblem=WZM_CFG.emblem
""" + pc + """
   if type(fn)=="function" and tostring(key):find("5e7f7308d27872c9",1,true) then
    Playercard[key]=function(controller,...)
     if isLocalProfile(0) then return end
     return fn(controller,...)
    end
   end""")
    s = once(s, 'lab.callingCard=tonumber(index) return',
             "lab.callingCard=tonumber(index);setting('calling_card',lab.callingCard);return")
    s = once(s, 'lab.emblem=tonumber(index) return',
             "lab.emblem=tonumber(index);setting('emblem',lab.emblem);return")
    # Only the native local party is used. Never reuse another player's lobby.
    s = section(s, '  -- LAN PLAY: other players are in our lobby.', '  return "local-create-match-lobby:',
                '  local rt=""\n')
    s = section(s, '-- The shared translator may be installed', "return 'map-choice-ready:'..lab.selectedMap",
                "bindMobile(menu,lab,trigger)\n")
    # The iOS resource tab owns download consent, including on a restored profile.
    s = section(s, 'if lab and lab.mapChoiceButton and lab.selectedMap=="mp_mgl_verdansk" and not lab.verdanskDownloadChecked then',
                'do local unused=(function()\nlocal lab=ProjectWZMLocalCustomization\nif not lab or not lab.mapChoiceButton', '')
    s = once(s,'  if not installed then return false end','  if not installed then settings(menu,selection,"content");return true end')
    s = once(s, "if state.brResurgence==2 and (state.map~='mp_mgl_verdansk' or rawget(_G,'ProjectWZMRumbleTest')~=true) then state.brResurgence=1 end   -- [rumble] dev only for now",
             "if state.brResurgence==2 and state.map~='mp_mgl_verdansk' then state.brResurgence=1 end")
    s = section(s, " do local G=rawget(_G,\"ProjectWZMGfx\") local sd=", ' -- Offline port: a run with the base',
                " state.side=WZM_CFG.team_side;state.hostTeam=state.side==1 and 1 or 2\n")
    s=once(s,'   -- BR retains its verified squad rules and placement.', '   setupRebirth(state)')
    # Recheck the same fields when the iOS lobby has published the recipe.
    options='{{"teamSize",state.squadSize},{"squadSize",state.squadSize},{"lastStand",1},{"lastStandHealth",100},{"lastStandTimer",60},{"allowArmor",true}}'
    rumble_rules='\n   if state.brResurgence==2 then state.brRules[#state.brRules+1]={"scoreLimit",300};state.brRules[#state.brRules+1]={"timeLimit",900} end'
    s=once(s,'   for _,pair in ipairs('+options+')do',
           '   state.brRules='+options+rumble_rules+'\n   for _,pair in ipairs(state.brRules)do')
    s=once(s,'   pcall(set,"commonOption","radarAlwaysOn",1)','')
    s=once(s,'     state.phase="error";state.error="rules-not-applied:"..pair[1]..":"..tostring(result)..":"..tostring(value)',
           '     cancelBRSetup(state,pair[1])')
    s=once(s,'    state.started=true   -- from here on the map loads: no cancel', '''    if state.mode=="br" then
     local valid,why=verifyBRRules(state,get,set)
     if not valid then
      cancelBRSetup(state,why)
      return
     end
     state.ruleStatus='checked-'..why
    end
    state.started=true   -- from here on the map loads: no cancel''')
    s=once(s,' state.map=selection.selectedMap',' state.localBR=nil;state.ruleStatus=nil;state.brRules=nil\n state.map=selection.selectedMap')
    # Resolve device-tier map variants (e.g. mp_mgl_verdansk_base / _high) using the
    # native device_spec dvar and FastFile check instead of the desktop ProjectWZMGfx table.
    s=once(s,'   do local G=rawget(_G,"ProjectWZMGfx") local t=type(G)=="table" and type(G.cfg)=="table" and tonumber(G.cfg.tier) or -1\n'
             '    if state.map=="mp_mgl_verdansk" and t>=1 then mapName=state.map..(t==2 and "_high" or "_base") end end',
             '   if resolveMapName then local ok,r=pcall(resolveMapName,state.map); if ok and type(r)=="string" and #r>0 then mapName=r end end')
    return s


def assemble():
    parts=(HERE/'matches.lua').read_text()
    parts=once(parts, 'local function settings(menu,lab,page)', (HERE/'resources.lua').read_text()+'\nlocal function settings(menu,lab,page)')
    controller=(HERE/'local.lua').read_text()
    logic=front_end((SHARED/'defaultLua.lua').read_text())
    data = (HERE/'rebirth.lua').read_text()+'\n'+parts+'\n'+(HERE/'finisher.lua').read_text()+'\nlocal function drive()\n'+logic+'\nend\n'+(HERE/'profile.lua').read_text()+'\n'+(HERE/'settings.lua').read_text()+'\n'+(HERE/'mobile.lua').read_text()+'\n'+(HERE/'practice.lua').read_text()
    return once(controller,'-- @shared-menus@',data)

-- Extra local match settings attached to the stock mobile mode card. The
-- original Home, Gear Up, operator, settings and in-match menus stay in place.
local mapTitles={mp_mgl_slaughterhouse='屠宰场',mp_mgl_rust='炼油厂',mp_mgl_hardhat='建筑工地',
                 mp_mgl_crash2='坠机之地',mp_mgl_escape4='重生岛',mp_mgl_verdansk='佛丹斯科'}
local function isBattleRoyale(id) return id=='mp_mgl_escape4' or id=='mp_mgl_verdansk' end
local function selectedBots(lab)
 if lab.selectedMap=='mp_mgl_verdansk' then return lab.botsVerdansk end
 if lab.selectedMap=='mp_mgl_escape4' then return lab.botsRebirth end
 return lab.botsAllies+lab.botsOpponents
end
local function verdanskLimit(size)
 return math.floor(32/size)*size-1
end
local function verdanskMax(lab)
 if lab.brResurgence==2 then return 31 end
 return verdanskLimit(lab.squadSize)
end
local function brModeTitle(lab)
 if lab.brResurgence==2 then return '混战模式' end
 if lab.brResurgence==1 then return '复生模式' end
 return '大逃杀'
end
local modeTitles={war='团队死斗',dom='占领战',koth='热点争夺',conf='击杀确认',dm='个人竞技',
 sd='经典爆破',gun='枪械之王',infect='感染模式',arena='枪战',ctf='夺旗战',grind='狗牌收集',
 hq='总部战',control='控制战',br='大逃杀'}
local rules={
 {'time','时间限制','timeLimit',{-1,60,120,180,300,600,900,1200,1800,0}},
 {'score','分数上限','scoreLimit',{-1,5,10,25,50,75,100,150,200,300,0}},
 {'wins','获胜回合数','winLimit',{-1,1,2,3,4,5,6,8,10}},
 {'lives','生命次数','numLives',{-1,1,2,3,5,10,0}},
 {'health','最大生命值','maxHealth',{-1,30,50,100,150,200,250,300,500,1000}},
 {'respawn','重生延迟','respawnDelay',{-1,0,1,2,3,5,10}},
 {'ff','友军伤害','friendlyFire',{-1,0,1,2,3}},
 {'hardcore','硬核模式','hardcoreModeOn',{-1,0,1},true},
 {'headshots','仅限爆头','headshotsOnly',{-1,0,1},true},
 {'killstreaks','连杀奖励','allowKillstreaks',{-1,0,1},true},
 {'perks','特长','allowPerks',{-1,0,1},true},
 {'killcam','击杀回放','showKillcam',{-1,0,1},true},
 {'radar','始终开启雷达','radarAlwaysOn',{-1,0,1},false,true}
}
local function matchRules(lab)
 local result={}
 for _,r in ipairs(rules) do
  local value=WZM_CFG['rule_'..r[1]] or -1
  for _,n in ipairs(r[4]) do
   if n==value and n>=0 then
    if r[5] then result[r[3]]=n==1 else result[r[3]]=n end
   end
  end
 end
 lab.rules=result
end
local function getChild(e,id)
 if not e then return end
 if e.id==id then return e end
 local c=e:getFirstChild()
 while c do local a=getChild(c,id); if a then return a end; c=c:getNextSibling() end
end
local function label(e,id,value)
 local child=getChild(e,id)
 if child and child.setText then child:setText(value) end
end
local function bindTap(b,action)
 local function press() action();return true end
 b:registerEventHandler('button_action',press)
 b:registerEventHandler('button_action_disable',press)
 if b.SetButtonDisabled then b:SetButtonDisabled(false) end
end
local function renderChoice(lab)
 local b=lab.mapChoiceButton
 if not b then return end
 local isBR=isBattleRoyale(lab.selectedMap)
 local n=selectedBots(lab)
 local mode=isBR and brModeTitle(lab) or modeTitles[lab.mpMode]
 local key=lab.selectedMap..mode..n
 if key==lab.titleKey then return end
 lab.titleKey=key
 label(b,'Title',mapTitles[lab.selectedMap])
 label(b,'Subtitle',mode..'  |  '..n..' 名电脑')
 pcall(function()
  local bg=getChild(b,'Background')
  if bg and bg.setImage then bg:setImage(RegisterMaterial(MP.GetLobbyMapImage(lab.selectedMap))) end
 end)
end
local function initChoices(lab)
 lab.selectedMap=WZM_CFG.last_map
 lab.mpMode=WZM_CFG.saved_mode
 lab.squadSize=WZM_CFG.saved_squad
 lab.botsMP=WZM_CFG.lab_bots_mp
 lab.botsAllies=WZM_CFG.lab_bots_allies or math.floor(lab.botsMP/2)
 lab.botsOpponents=WZM_CFG.lab_bots_opponents or lab.botsMP-lab.botsAllies
 lab.botDifficultyAllies=math.min(3,WZM_CFG.lab_bot_diff_allies or 0)
 lab.botDifficultyOpponents=math.min(3,WZM_CFG.lab_bot_diff_opponents or 0)
 lab.botDifficulty=lab.botDifficultyOpponents
 lab.brDifficulty=math.min(4,WZM_CFG.lab_br_difficulty or 0)
 lab.botsRebirth=WZM_CFG.lab_bots_rebirth
 lab.brResurgence=WZM_CFG.lab_br_resurgence or 1
 lab.botsVerdansk=WZM_CFG.lab_bots_verdansk
 rawset(_G,'ProjectWZMBRBots',{mp_mgl_escape4=64,mp_mgl_verdansk=31})
 rawset(_G,'ProjectWZMBRLobby',{mp_mgl_escape4=68,mp_mgl_verdansk=32})
 rawset(_G,'ProjectWZMBRResurgence',{mp_mgl_escape4='resurgence_mgl'})
 matchRules(lab)
end
local function updateChoices(lab)
 local large=lab.selectedMap=='mp_mgl_verdansk'
 local rebirth=lab.selectedMap=='mp_mgl_escape4'
 if large then
  if lab.brResurgence~=2 then lab.brResurgence=0 end
  lab.botsVerdansk=math.min(lab.botsVerdansk,verdanskMax(lab))
 elseif rebirth then
  if lab.brResurgence==2 then lab.brResurgence=1 end
 end
 local savedBR=rebirth and lab.brResurgence
  or (large and (lab.brResurgence==2 and 2 or (WZM_CFG.lab_br_resurgence==1 and 1 or 0)))
  or (WZM_CFG.lab_br_resurgence~=nil and WZM_CFG.lab_br_resurgence or lab.brResurgence)
 lab.botsMP=lab.botsAllies+lab.botsOpponents
 lab.botDifficulty=lab.botDifficultyOpponents
 for k,v in pairs({last_map=lab.selectedMap,saved_mode=lab.mpMode,saved_squad=lab.squadSize,
  lab_bots_mp=lab.botsMP,lab_bots_allies=lab.botsAllies,lab_bots_opponents=lab.botsOpponents,
  lab_bot_diff_allies=lab.botDifficultyAllies,lab_bot_diff_opponents=lab.botDifficultyOpponents,
  lab_bots_rebirth=lab.botsRebirth,lab_bots_verdansk=lab.botsVerdansk,
  lab_br_resurgence=savedBR,lab_br_difficulty=lab.brDifficulty}) do setting(k,v) end
 matchRules(lab)
 renderChoice(lab)
end

local GOLD,WHITE,BASE,PANEL,SOFT=16768512,16777215,592910,1711919,12306125
local function bounds(e,x,y,w,h)
 e:SetAnchorsAndPosition(.5,.5,.5,.5,x*_1080p,(x+w)*_1080p,y*_1080p,(y+h)*_1080p)
end
local function fill(o,x,y,w,h,c,a)
 local e=LUI.UIImage.new();bounds(e,x,y,w,h);e:SetRGBFromInt(c);e:SetAlpha(a or 1);o:addElement(e);return e
end
local function text(o,v,x,y,w,h,size,c,left)
 local e=LUI.UIText.new();bounds(e,x,y,w,h)
 e:SetFont(FONTS.GetFont(FONTS.PrimaryBold.File))
 e:SetFontSize(size*_1080p)
 e:SetAlignment(left and LUI.Alignment.Left or LUI.Alignment.Center)
 e:SetRGBFromInt(c or WHITE)
 e:setText(tostring(v));o:addElement(e)
 return e
end
local function press(o,id,x,y,w,h,act)
 local b=LUI.UIButton.new();b.id=id;bounds(b,x,y,w,h);bindTap(b,act);o:addElement(b)
end
local function option(o,id,name,x,y,w,h,selected,act)
 fill(o,x,y,w,h,selected and GOLD or PANEL,selected and 1 or .95)
 text(o,name,x+4,y+(h-42)/2,w-8,42,32,selected and BASE or WHITE)
 press(o,id,x,y,w,h,act)
end
local function change(vals,v,d)
 local idx=1;for i,k in ipairs(vals)do if v==k then idx=i end end
 return vals[(idx+d-1)%#vals+1]
end
local function ruleName(r,v)
 if v==-1 then return '游戏默认' end
 if r[5] or r[6] then return v==1 and '开' or '关' end
 if r[1]=='ff' then return ({'关闭','开启','反弹','共同承担'})[v+1] end
 if r[1]=='respawn' then return v..' 秒' end
 if v==0 then return '无限制' end
 if r[1]=='time' then return math.floor(v/60)..' 分钟' end
 return v
end

local function settings(menu,lab,page)
 local current=rawget(_G,'ProjectWZMMatchStart')
 if current and current.phase~='idle' then return end
 if lab.mapOverlay then lab.mapOverlay:RemoveFromParent();lab.mapOverlay=nil end
 local function close()
  if lab.mapOverlay then lab.mapOverlay:RemoveFromParent();lab.mapOverlay=nil end
  updateChoices(lab)
 end
 local function show(where) updateChoices(lab);settings(menu,lab,where or page) end
 local o=LUI.UIButton.new();o.id='LocalMatchOptions';o:SetAnchorsAndPosition(0,0,0,0,0,0,0,0)
 lab.mapOverlay=o
 fill(o,-2000,-1000,4000,2000,BASE,.95)
 fill(o,-1500,-540,3000,105,0,.54)
 option(o,'LPBack','<',-920,-522,85,70,false,close)
 text(o,'本地对局',-798,-512,310,58,46,WHITE,true)
 local isBR=isBattleRoyale(lab.selectedMap)
 local large=lab.selectedMap=='mp_mgl_verdansk'
 local pages={{'map','地图'},{'mode','模式'},{'bots','人机'},{'rules','规则'},{'content','资源'}}
 for i,tab in ipairs(pages)do
  local key=tab[1]
  local x=-380+(i-1)*258
  local on=key==page
  text(o,tab[2],x,-508,235,50,38,on and GOLD or WHITE)
  if on then fill(o,x+31,-444,173,6,GOLD) end
  press(o,'LPPage_'..key,x,-536,236,101,function()show(key)end)
 end
 local function picker(id,title,v,x,y,w,fn)
  fill(o,x,y,w,96,PANEL,.98);text(o,title,x+28,y+27,w-365,48,32,WHITE,true)
  text(o,v,x+w-294,y+26,210,46,30,GOLD)
  option(o,id..'Down','<',x+w-372,y+7,83,82,false,function()fn(-1);show()end)
  option(o,id..'Up','>',x+w-90,y+7,83,82,false,function()fn(1);show()end)
 end
 if page=='map' then
  local list={'mp_mgl_slaughterhouse','mp_mgl_rust','mp_mgl_hardhat','mp_mgl_crash2','mp_mgl_escape4','mp_mgl_verdansk'}
  local installed=verdanskInstalled(lab)
  for i,ref in ipairs(list)do
   local id=ref
   local x,y=-902+((i-1)%3)*610,-374+math.floor((i-1)/3)*359
   local active=lab.selectedMap==id
   fill(o,x-5,y-5,590,334,active and GOLD or PANEL)
   local img=LUI.UIImage.new();bounds(img,x,y,580,324)
   if pcall(function()img:setImage(RegisterMaterial(MP.GetLobbyMapImage(id)))end) then o:addElement(img) end
   fill(o,x,y+242,580,82,0,.76)
   text(o,mapTitles[id],x+26,y+261,420,50,37,WHITE,true)
   local missing=id=='mp_mgl_verdansk' and not installed
   text(o,missing and '查看资源' or active and '已选择' or (isBattleRoyale(id) and '战区' or '多人'),x+424,y+267,144,40,27,active and GOLD or SOFT)
   press(o,'LPMap_'..id,x,y,580,324,function()
    if missing then show('content');return end
    if id=='mp_mgl_escape4' and lab.selectedMap~='mp_mgl_escape4' then
     lab.brResurgence=(WZM_CFG.lab_br_resurgence==0) and 0 or 1
    elseif id=='mp_mgl_verdansk' and lab.selectedMap~='mp_mgl_verdansk' then
     lab.brResurgence=(WZM_CFG.lab_br_resurgence==2) and 2 or 0
    end
    lab.selectedMap=id;show('mode')
   end)
  end
 elseif page=='mode' then
  if isBR then
   option(o,'Classic','大逃杀',-735,-302,700,112,lab.brResurgence==0,function()lab.brResurgence=0;show()end)
   if large then
    option(o,'Rumble','混战模式',35,-302,700,112,lab.brResurgence==2,function()lab.brResurgence=2;show()end)
   else
    option(o,'Resurgence','复生模式',35,-302,700,112,lab.brResurgence==1,function()lab.brResurgence=1;show()end)
   end
   if large and lab.brResurgence==2 then
    text(o,'两队混战，支持阵亡复活，人数由「人机」页决定。',-735,-118,1470,56,34,SOFT)
   else
    picker('Squad','小队人数',lab.squadSize,-735,-130,1470,function(d)lab.squadSize=change({1,2,3,4},lab.squadSize,d)end)
   end
  else
   for i,m in ipairs(ProjectWZMMPModes)do
    local id=m.ref
    option(o,'LPMode_'..id,modeTitles[id] or m.name,-898+(i-1)%3*610,-355+math.floor((i-1)/3)*138,
      574,115,lab.mpMode==id,function()lab.mpMode=id;show('bots')end)
   end
  end
 elseif page=='bots' then
  local function row(index,title,key,vals,names)
   picker(key,title,names and names[lab[key]+1] or lab[key],-767,-333+128*(index-1),1534,
    function(d)lab[key]=change(vals,lab[key],d)end)
  end
  local diffs={'新兵','普通','困难','老兵'}
  local brDiffs={'新兵','普通','困难','老兵','精英'}
  if isBR then
   if large then
    row(1,'电脑人数','botsVerdansk',{1,2,4,8,12,16,20,24,28,verdanskMax(lab)})
   else
    row(1,'电脑人数','botsRebirth',{1,2,4,8,12,16,20,24,28,31,36,40,44,48,52,56,60,64})
   end
   row(2,'难度','brDifficulty',{0,1,2,3,4},brDiffs)
  else
   row(1,'己方电脑','botsAllies',{0,1,2,3,4,5})
   row(2,'己方难度','botDifficultyAllies',{0,1,2,3},diffs)
   row(3,'敌方电脑','botsOpponents',{0,1,2,3,4,5,6})
   row(4,'敌方难度','botDifficultyOpponents',{0,1,2,3},diffs)
   picker('Side','我的阵营',WZM_CFG.team_side==1 and '科塔克' or '特种兵团',-767,179,1534,
    function()setting('team_side',1-WZM_CFG.team_side)end)
  end
 elseif page=='rules' then
  if isBR then
   text(o,large and lab.brResurgence==2
    and '混战模式采用默认 300 分 / 15 分钟规则，人数请在「人机」页调整。'
    or '战区采用地图默认规则，请在「模式」中选择小队人数。',-900,-128,1800,66,42)
  else
   for i,r in ipairs(rules) do
    local k,values='rule_'..r[1],r[4]
    local v=WZM_CFG[k] or -1
    picker(k,r[2],ruleName(r,v),i<=7 and -896 or 14,-394+((i-1)%7)*107,878,
        function(d)setting(k,change(values,v,d))end)
   end
   option(o,'ResetRules','全部重置',14,248,878,96,false,function()
    for _,r in ipairs(rules)do setting('rule_'..r[1],-1) end
    show()
   end)
  end
 elseif page=='content' then
  showContent(o,menu,lab,show)
 end
 fill(o,-1500,390,3000,150,0,.44)
 text(o,mapTitles[lab.selectedMap]..'    /    '..(isBR and brModeTitle(lab) or modeTitles[lab.mpMode])..
  '    /    '..selectedBots(lab)..' 名电脑',-898,441,1270,52,36,WHITE,true)
 option(o,'LPDone','完成',476,411,422,103,true,close)
 o:registerEventHandler('button_secondary',function()close();return true end)
 menu:addElement(o)
end
local function bindMobile(menu,lab,trigger)
 initChoices(lab)
 lab.titleKey=nil
 lab.refreshMapLabels=function() renderChoice(lab) end
 bindTap(trigger,function()settings(menu,lab,'map')end)
 updateChoices(lab)
 local hub=menu.MobileMainHubLayout
 local panel=hub.MobilePlayPanel
 if hub.DownloadingButton then bindTap(hub.DownloadingButton,function()settings(menu,lab,'content')end) end
 if panel.MobilePrivateMatchLobbyButton then
  bindTap(panel.MobilePrivateMatchLobbyButton,function()settings(menu,lab,'bots')end)
 end
end

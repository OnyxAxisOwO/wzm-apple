-- Run `lua tools/test_mobile_locale.lua` from the repository root. Exercise the actual widget
-- callbacks without the engine, including the scripts' native load order.
WZM_CFG={lang='zh',platform='ios',menu_style='mobile'}
for _,script in ipairs({'wzmSurvival','wzmShop','wzmLocaleZh','wzmGraphics'}) do
 dofile('recomp_lab/'..script..'.lua')
end
local G=ProjectWZMGfx
local compile=loadstring or load
assert(G.ios and not G.android)
do
 local oldCmd,oldGn,oldRing,oldShown=G.cmd,G.gn,G.navRingEl,G.navShown
 local removed,events=0,0
 G.gn={tick=10,menu={}}
 G.navRingEl={RemoveFromParent=function() removed=removed+1 end}
 G.navShown=true
 G.navWant,G.wheelNav=1,1
 G.cmd=function() events=events+1 end
 G.navTick({pad_connected=0,pad_nav_seq=42})
 assert(removed==1 and events==2 and not G.navShown and G.gn.tick==0)
 G.navTick({pad_connected=0,pad_nav_seq=43})
 assert(removed==1 and events==2 and G.navSeq==43 and G.gn.tick==0)
 G.cmd,G.gn,G.navRingEl,G.navShown=oldCmd,oldGn,oldRing,oldShown
 G.iosTouchOnly,G.navWant,G.wheelNav,G.navSeq=nil,nil,nil,nil
end
local nChecks=0
local function eq(actual,expected)
 nChecks=nChecks+1
 assert(actual==expected,('got %s, expected %s'):format(tostring(actual),tostring(expected)))
end
local function formats(s)
 local r={}
 for fmt in s:gmatch('%%[0-9]*[sd]') do r[#r+1]=fmt end
 return table.concat(r,' ')
end
do
 local rates={}
 for _,row in ipairs(G.tabs[1].rows) do
  if row.key=='fps_limit' then for _,opt in ipairs(row.opts) do rates[#rates+1]=opt[1] end end
 end
 eq(table.concat(rates,','),'0,30,40,60,90,120')
end
for k,v in pairs(ProjectWZMLocaleZh.exact) do
 eq(formats(v),formats(k))
end
-- Skip-match-summary runs on the frontend even before inGame exists.
DataSources={}
local origPcall=pcall
pcall=function(f,...) return true,f(...) end
G.aarSkipTick()
pcall=origPcall
eq(G.aarSkip.n,0)
local function noop() end
local methods={}
for _,k in ipairs({'SetFont','SetFontSize','SetAlignment','SetRGBFromInt','SetAlpha','SetButtonDisabled','SetHandleMouse','RemoveFromParent'}) do methods[k]=noop end
function methods:setText(s) self.label=s end
function methods:registerEventHandler(k,fn) self.events[k]=fn end
function methods:SetAnchorsAndPosition(_,_,_,_,x0,x1,y0,y1) self.rect={x0,x1,y0,y1} end
function methods:getFirstChild() return self.children[1] end
function methods:getNextSibling() return self.nextSibling end
function methods:addElement(kid)
 if #self.children>0 then self.children[#self.children].nextSibling=kid end
 self.children[#self.children+1]=kid
end
local function widget(id,parent)
 local w=setmetatable({id=id,children={},events={}},{__index=methods})
 if parent then parent:addElement(w) end
 return w
end
local function labels(w)
 local t={}
 local function walk(e)
  if e.label then t[#t+1]=e.label end
  for _,c in ipairs(e.children) do walk(c) end
 end
 walk(w)
 return table.concat(t,'\n')
end
local function expect(w,needle)
 local s=labels(w)
 assert(s:find(needle,1,true),needle..' missing in '..s)
end
local function layout(o)
 for i,w in ipairs(o.children) do
  local a=w.rect
  if i>1 then
   assert(a[1]>=-960 and a[2]<=960 and a[3]>=-540 and a[4]<=540)
   for j=2,i-1 do
    local b=o.children[j].rect
    assert(a[2]<=b[1] or b[2]<=a[1] or a[4]<=b[3] or b[4]<=a[3],tostring(w.id)..' overlaps '..tostring(o.children[j].id))
   end
  end
 end
end
local function click(o,id)
 for _,w in ipairs(o.children) do
  if w.id==id then return w.events.button_action() end
 end
 error(id..' missing')
end
_1080p=1
FONTS={GetFont=noop,PrimaryBold={}}
local menu=widget('MainMenuMobile')
local trigger=widget('MobileGameModeSelected',menu)
local title=widget('Title',trigger)
local subtitle=widget('Subtitle',trigger)
local top={name=menu.id,onTop=true,menu=menu}
LUI={primaryRoot=menu,Alignment={},FlowManager={GetFlowManager=noop,GetStackTop=function()return top end}}
for _,k in ipairs({'UIButton','UIImage','UIText','UIElement'}) do LUI[k]={new=widget} end
DataSources.frontEnd={frontend3D={isSceneRenderable={GetValue=function() return true end}}}
local mapChanges=0
Dvar={e3cb005036e0c0f=function()mapChanges=mapChanges+1 end}
ProjectWZMOldMapsFound={'mp_mgl_luxury','mp_mgl_shipment_iw9'}
local lab={autoReady=true}
ProjectWZMLocalCustomization=lab
-- Run only the picker block; the other blocks need actual engine bindings.
local f=assert(io.open('recomp_lab/defaultLua.lua'))
local script=f:read('*a')
f:close()
assert(compile(script))
local start=assert(script:find("rawset(_G,'ProjectWZMMPMaps',{",1,true))
local stop=assert(script:find('end)() end',start,true))
local tick=assert(compile(script:sub(start,stop-1)))
tick()
eq(title.label,'屠宰场')
eq(subtitle.label,'团队死斗 | 11 名电脑')
eq(#ProjectWZMMPMaps,6)
eq(#ProjectWZMMPModes,13)
G.cfg.lang='en'
tick()
eq(title.label,'MEAT')
eq(subtitle.label,'TEAM DEATHMATCH | 11 BOTS')
eq(mapChanges,1)
G.cfg.lang='zh'
tick()
eq(mapChanges,1)
trigger.events.button_action()
layout(lab.mapOverlay)
expect(lab.mapOverlay,'电脑难度')
expect(lab.mapOverlay,'电脑人数（分配至两队，最多 11 名）')
assert(not labels(lab.mapOverlay):find('[A-Z]'))
click(lab.mapOverlay,'LocalMap_mp_mgl_rust')
click(lab.mapOverlay,'LocalMode_dom')
eq(lab.selectedMap,'mp_mgl_rust')
eq(lab.mpMode,'dom')
eq(title.label,'炼油厂')
eq(subtitle.label,'占领战 | 11 名电脑')
click(lab.mapOverlay,'LocalBR')
expect(lab.mapOverlay,'福尔丹斯克（暂不可用）')
click(lab.mapOverlay,'LocalMap_mp_mgl_escape4')
layout(lab.mapOverlay)
expect(lab.mapOverlay,'小队人数')
expect(lab.mapOverlay,'电脑人数（此地图最多 64 名）')
click(lab.mapOverlay,'LocalSquad_3')
eq(subtitle.label,'三排 | 31 名电脑')
click(lab.mapOverlay,'LocalModeDone')
eq(lab.mapOverlay,nil)
lab.selectedMap='mp_mgl_rust'
lab.botsMP=1
tick()
eq(subtitle.label,'占领战 | 1 名电脑')
G.lobbyLab=function() return nil end
G.playOpen(menu,'mode')
expect(G.playOverlay,'占领并坚守三个据点以持续得分。')
assert(not labels(G.playOverlay):find('[A-Z]'),labels(G.playOverlay))
G.playClose()
G.lan.list={'|mapname|mp_mgl_rust|gametype|dom|hostname|TUX|'}
G.lanOpen(menu)
expect(G.lanOverlay,'炼油厂 占领战')
expect(G.lanOverlay,'TUX')
G.lanClose()
G.open(menu)
expect(G.overlay,'设置自动保存')
assert(not labels(G.overlay):find('F10'))
G.close()
for i,t in ipairs(G.tabs) do
 for _,row in ipairs(t.rows) do assert(G.tr(row.label)~=row.label,row.label) end
 G.tab=i
 G.gfxTop=1
 G.open(menu)
 for j=1,G.gfxMaxTop do
  local s=labels(G.overlay)
  assert(not s:find('F10') and not s:find('after restart'),s)
  G.gfxScroll(1)
 end
 G.close()
end
top=nil
WZMSurvival=nil
WZMShop.devMock=true
WZMShop.tick(menu)
assert(WZMShop.open())
WZMShop.tick(menu)
local st=WZMShop._st
assert(st.o and not st.updErr,st.updErr or table.concat(st.log,'\n'))
expect(st.o,'生存商店')
expect(st.o,'补充弹药')
expect(st.o,'即将开始第 3 波')
expect(st.o,'休整时间')
expect(st.o,'关闭')
-- Enemy pins stay bound to the same entity while the distance changes.
function methods:SetupAnchoredElement(opts) self.anchor=opts end
function methods:getRect() return self.rect[1],self.rect[3],self.rect[2],self.rect[4] end
function methods:SetZRotation(degrees) self.rotation=degrees end
function methods:RemoveFromParent() self.removed=true end
CONDITIONS={InGame=function()return true end}
G.topName=nil
G.overlay=nil
local marks={ios_enemies={{1,40},{4,45}}}
G.enemyTick(marks)
local layer=G.enemyLayer
local pin=layer.pins[1]
eq(layer.root._wzmNoInput,true)
eq(pin.element.anchor.entityNum,1)
eq(pin.element.anchor.snapToScreenEdges,false)
eq(pin.label.label,'40m')
local stale=layer.pins[4].element
eq(pin.shown,true)
eq(layer.pins[4].shown,false)
stale.rect={100,172,-32,32}
G.enemyTick(marks)
eq(layer.pins[4].shown,true)
G.enemyTick({ios_enemies={{1,39}}})
eq(layer.pins[1],pin)
eq(pin.label.label,'39m')
eq(stale.removed,true)
eq(layer.pins[4],nil)
G.topName='MobileIngameLoadoutSelection'
G.enemyTick(marks)
eq(layer.root.removed,true)
eq(G.enemyLayer,nil)
G.topName=nil
G.enemyTick(marks)
G.enemyTick({})
eq(G.enemyLayer,nil)
G.ios=false
G.enemyTick(marks)
eq(G.enemyLayer,nil)
print('Mobile UI and locale checks passed ('..nChecks..' value comparisons)')

-- 202409120, offline profile only. Keep the game's execution selection,
-- eligibility test, touch handlers, animation, damage and scoring intact.
local prepareFinisher,updateFinisher
do
 local function equipment(group,ref)
  return PLAYER_DATA.IO(0,group).customizationSetup.operatorCustomization[ref].execution
 end
 local function completePair(ref,a,b)
  local list=OPERATOR.GetExecutionsForOperator(ref,0)
  if type(list)~='table' then return 0 end
  local known={}
  for _,entry in ipairs(list) do
   local index=type(entry)=='table' and tonumber(entry.lootIndex)
   if index and index>=0 and index%1==0 and entry.isUnlocked~=false then known[index]=true end
  end
  local first,second=equipment(a,ref),equipment(b,ref)
  local left,right=first:get(),second:get()
  if (left~=nil and not tonumber(left)) or (right~=nil and not tonumber(right)) then return 0 end
  left,right=tonumber(left),tonumber(right)
  local missing,selected
  -- Zero may itself be a valid catalog entry. Never replace a nonempty
  -- loadout or import a different mode's choice.
  if known[left] and not known[right] and (right==nil or right==0) then
   missing,selected=second,left
  elseif known[right] and not known[left] and (left==nil or left==0) then
   missing,selected=first,right
  end
  if missing and selected>0 and missing:set(selected)~=false and tonumber(missing:get())==selected then return 1 end
  return 0
 end
 function prepareFinisher(br)
  local lab=rawget(_G,'ProjectWZMLocalCustomization')
  if not lab or not lab.explicitLocalIO or not offline() or state.inMatch then return 0 end
  local group=CoD.StatsGroup
  local a,b
  if br then a,b=group.WZPrivateLoadouts,group.WZRankedLoadouts
  else a,b=group.PrivateLoadouts,group.RankedLoadouts end
  if a==nil or b==nil or a==b then return 0 end
  local seen,n={},0
  for _,side in ipairs({0,1}) do
   local ok,ref=pcall(OPERATOR.GetEquippedOperatorRef,0,side)
   if ok and type(ref)=='string' and ref~='' and not seen[ref] then
    seen[ref]=true
    local good,changed=pcall(completePair,ref,a,b)
    if good then n=n+changed end
   end
  end
  state.finisher='paired-'..n
  return n
 end

 local SCAN_INTERVAL=30
 local waitingScans=0
 local source,button,mountedRoot,held,down,active,widget,status=nil,nil,nil,nil,0,false,nil,'idle'
 local found,checked,command,lastRoot,scanTicks,lastIter=nil,false,nil,nil,0,nil
 local function getGetter(ds) return ds.GetValue end
 local function getId(e) return e.id end
 local function getFirstChild(e) return e.getFirstChild and e:getFirstChild() end
 local function getNextSibling(e) return e.getNextSibling and e:getNextSibling() end
 local function checkWidget(e)
  local h=e.m_eventHandlers
  return type(h)=='table' and h.touchbegin and h.touchend and e.processEventNoDispatch and true or false
 end
 local function validWidget(e)
  if not e then return false end
  local ok,good=pcall(checkWidget,e)
  return ok and good==true
 end
 local function readModel(ds)
  if not ds then return nil,false end
  local ok,fn=pcall(getGetter,ds)
  if not ok or not fn then return nil,false end
  local good,v=pcall(fn,ds,0)
  if not good then return nil,false end
  if type(v)=='boolean' or type(v)=='number' then return v==true or v==1,true end
  return nil,true
 end
 local lastPlayer
 local function flag(key)
  local p=DataSources and DataSources.inGame and DataSources.inGame.player
  if p~=lastPlayer then source=nil;lastPlayer=p end
  local ds=p and p[key]
  if ds then
   local v=readModel(ds)
   if v~=nil then return v end
  end
  local cached=source and source[key]
  if cached then
   local v,ok=readModel(cached)
   if not ok then
    source[key]=nil
    cached=nil
   elseif v~=nil then
    return v
   end
  end
  if not cached then
   local ctor=LUI and LUI.DataSourceInControllerModel and LUI.DataSourceInControllerModel.new
   if ctor then
    local ok,x=pcall(ctor,'cg.player.'..key)
    if ok and x then
     local v,valid=readModel(x)
     if valid then
      source=source or {}
      source[key]=x
      if v~=nil then return v end
     end
    end
   end
  end
 end
 local function usable()
  return active and state.inMatch and state.localHost==true
     and root and LUI and LUI.primaryRoot==root and not topMenu()
     and not (state.combat and state.combat.over)
     and flag('executionHintEnabled')==true and not flag('isInExecution')
     and not flag('isInExecutionAsAttacker') and not flag('isInExecutionAsVictim')
 end
 local ranks={ExecutionButton=4,FinishingMoveButton=4,ExecuteButton=4,
              MeleeExecutionButton=3,MeleeButton=2,MeleeAttackButton=2}
 local function shouldScan(force)
  if force then return true end
  scanTicks=scanTicks+1
  local iter=state.iter
  if type(iter)=='number' and iter~=lastIter and iter%SCAN_INTERVAL==0 then
   return true
  end
  lastIter=iter
  return scanTicks>=SCAN_INTERVAL
 end
 local function findWidget()
  local best,bestId,rank,steps,seen=nil,nil,0,0,{}
  local function visit(e,depth)
   if not e or seen[e] or depth>24 or rank==4 or steps>=4096 then return end
   seen[e]=true
   steps=steps+1
   if e==button then return end
   local okId,id=pcall(getId,e)
   local r=okId and ranks[id]
   if r and r>rank and validWidget(e) then best,bestId,rank=e,id,r end
   if rank==4 then return end
   local ok,c=pcall(getFirstChild,e)
   while ok and c and not seen[c] and depth<24 do
    visit(c,depth+1)
    if rank==4 or steps>=4096 then return end
    ok,c=pcall(getNextSibling,c)
   end
  end
  visit(root,0)
  command=nil
  if not best and Engine and type(native)=='function' then
   local ok,run=pcall(native,Engine,'b81a5136c5503e4')
   if ok and type(run)=='function' then command=run end
  end
  checked=true
  found=bestId or command and 'melee-cmd' or 'no-button'
  scanTicks=0
  lastIter=state.iter
  return best
 end
 local function send(w,name,ev,inside)
  return w:processEventNoDispatch({name=name,controller=0,target=w,id=ev.id,
        inside=inside,x=ev.x,y=ev.y,time=ev.time})
 end
 local function release(ev,cancelled)
  local h=held
  if not h or (ev and ev.id~=nil and ev.id~=h.id) then return end
  held=nil;down=0
  -- Pair the original input even if the hint, local roster or HUD vanished.
  if h.command then
   local ok,result=pcall(h.command,'-melee',0)
   if not ok or result==false then status='release-error' end
  elseif h.root and LUI and LUI.primaryRoot==h.root then
   local e=ev or h
   local last={id=h.id,x=e.x or h.x,y=e.y or h.y,time=e.time or h.time}
   if not pcall(send,h.widget,'touchend',last,not cancelled) then status='release-error' end
  end
  if status=='pressed' then status='released' end
 end
 local function clear()
  release(nil,true)
  if button then
   local old=button;button=nil;mountedRoot=nil
   pcall(old.RemoveFromParent,old)
  end
 end
 local function resetCache(dropSource)
  clear()
  widget=nil;command=nil;checked=false;found=nil;status='idle';scanTicks=0;lastIter=nil
  waitingScans=0
  if dropSource then source=nil;lastPlayer=nil end
 end
 local function display()
  local b=LUI.UIButton.new()
  b.id='LocalExecutionHold'
  bounds(b,255,62,310,110)
  fill(b,-155,-55,310,110,BASE,.91)
  fill(b,-155,-55,6,110,GOLD,1)
  text(b,'长按处决',-150,-24,300,48,36,GOLD)
  b:registerEventHandler('touchbegin',function(_,e)
   if b~=button or mountedRoot~=root or held or not e or e.id==nil or e.inside==false or not usable() then return true end
   -- Refresh target on real touch so a late ExecutionButton or post-respawn
   -- widget supersedes any stale cache before dispatching input.
   widget=findWidget()
   if not widget and not command then clear();status='no-button';return true end
   local h={id=e.id,x=e.x,y=e.y,time=e.time,widget=widget,command=command,root=root}
   held=h
   local ok,result
   if widget then ok=pcall(send,widget,'touchbegin',e,true)
   else ok,result=pcall(command,'+melee',0) end
   if not ok or result==false then release(nil,true);status='input-error'
   elseif held==h then
    status='pressed'
    -- Independent watchdog if the touch-end event gets lost. A stale
    -- timer must never release a later press, even with a recycled ID.
    if root.Wait then
     local wOk,waiter=pcall(root.Wait,root,2000)
     if wOk and waiter then
      waiter.onComplete=function()if held==h then release(nil,true) end end
     end
    end
   end
   return true
  end)
  b:registerEventHandler('touchend',function(_,e)
   if b==button then release(e,e and e.inside==false) end
   return true
  end)
  b:registerEventHandler('touchcancel',function(_,e)
   if b==button then release(e,true) end
   return true
  end)
  b:registerEventHandler('touchmove',function(_,e)
   if b==button and e and (e.inside==false or mountedRoot~=root or not usable()) then release(e,true) end
   return true
  end)
  for _,event in ipairs({'touchleave','touchcancelled','lose_focus','lost_focus','popup_active','visibility_changed'}) do
   b:registerEventHandler(event,function()
    if b==button then release(nil,true) end
   end)
  end
  if b.SetHandleTouchTree then b:SetHandleTouchTree(true) end
  root:addElement(b)
  button=b
  mountedRoot=root
 end
 function updateFinisher(live)
  active=live==true
  if lastRoot~=root then
   resetCache(true)
   lastRoot=root
  end
  if not active or not state.inMatch or not root or not LUI or LUI.primaryRoot~=root or topMenu() then
   resetCache(true)
   state.finisher='idle'
  elseif flag('isInExecutionAsAttacker') then
   resetCache(false)
   state.finisher='attacker'
  elseif not usable() then
   clear();widget=nil;command=nil;status='idle'
   local hint=flag('executionHintEnabled')
   -- Limit whole-tree discovery while waiting. A real eligibility change
   -- always starts a fresh search even after the initial probes finish.
   if (hint==nil or waitingScans<5) and shouldScan(not checked) then
    if hint==nil then source=nil;hint=flag('executionHintEnabled') end
    if waitingScans<5 then
     waitingScans=waitingScans+1
     findWidget()
    else
     scanTicks=0;lastIter=state.iter
    end
    command=nil
   end
   state.finisher=(hint==nil and 'no-model-' or 'waiting-')..(found or 'no-button')
  else
   if not held then
    local stale=widget~=nil and not validWidget(widget)
    if stale then widget=nil end
    if shouldScan(status=='idle' or stale) then
     widget=findWidget()
     if widget or command then
      if status=='idle' or status=='no-button' then status='ready' end
     else
      clear()
      status='no-button'
     end
    end
   end
   if (widget or command) and not button then display() end
   if held then
    down=down+1
    if down>88 then release(nil,true) end
   end
   state.finisher=(widget or command) and ((found or 'no-button')..'-'..status) or status
  end
  return state.finisher
 end
end

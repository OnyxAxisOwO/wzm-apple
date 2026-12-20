"""Offline tests of the local finisher bridge with Lua 5.1 HUD objects."""
from pathlib import Path
import unittest

try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime = None

@unittest.skipIf(LuaRuntime is None, 'requires lupa.lua51')
class FinisherTest(unittest.TestCase):
    def setUp(self):
        self.vm = LuaRuntime(unpack_returned_tuples=True)
        self.vm.execute("""
          state={localHost=true,inMatch=true,iter=1}
          events={}
          function record(w,ev) events[#events+1]=ev;assert(ev.target==w) end
          function obj(id)
           local x={id=id,m_eventHandlers={}}
           x.getFirstChild=function(e)return e.first end
           x.getNextSibling=function(e)return e.next end
           x.addElement=function(e,b) visible=b end
           x.RemoveFromParent=function(e)if visible==e then visible=nil end end
           x.registerEventHandler=function(e,k,fn)e.m_eventHandlers[k]=fn end
           return x
          end
          function nativeButton(id)
           local x=obj(id)
           x.m_eventHandlers={touchbegin=record,touchend=record}
           x.processEventNoDispatch=record
           return x
          end
          function press(name,id,inside)
           local e={id=id,inside=inside or false,time=200,x=1270,y=602}
           return visible.m_eventHandlers[name](visible,e)
          end
          root=obj('HUD')
          melee=nativeButton('MeleeButton')
          root.first=melee
          LUI={primaryRoot=root,UIButton={new=function()return obj('new')end}}
          function bounds()end
          function fill()end
          function text()end
          function topMenu() return menu end
          function flag(k) return {GetValue=function() return flags[k] end} end
          flags={executionHintEnabled=true,isInExecution=false}
          DataSources={inGame={player={executionHintEnabled=flag('executionHintEnabled'),
            isInExecution=flag('isInExecution'),
            isInExecutionAsAttacker=flag('isInExecutionAsAttacker')}}}
          ProjectWZMLocalCustomization={explicitLocalIO=true}
          isLocal=true
          function offline()return isLocal end
          commands={}
          timers={}
          root.Wait=function(owner,ms)
            assert(ms==2000)
            local item={}
            timers[#timers+1]=item
            return item
          end
          function supportCommands()
            Engine={}
            native=function(engine,key)
             assert(engine==Engine and key=='b81a5136c5503e4')
             return function(cmd,controller)
               assert(controller==0)
               commands[#commands+1]=cmd
               if reject and cmd=='+melee' then error('test failure') end
             end
            end
          end
          CoD={StatsGroup={PrivateLoadouts=4,RankedLoadouts=3,
                         WZPrivateLoadouts=7,WZRankedLoadouts=6}}
          choices={{lootIndex=27},{lootIndex=10},{lootIndex=40,isUnlocked=false}}
          OPERATOR={GetEquippedOperatorRef=function(c,s)return 'test' end,
           GetExecutionsForOperator=function()return choices end}
          inventory={[3]=27,[4]=0,[6]=10,[7]=0}
          PLAYER_DATA={IO=function(controller,group)
           assert(controller==0)
           local n={get=function()return inventory[group] end,
                     set=function(self,v)inventory[group]=v;return true end}
           return {customizationSetup={operatorCustomization={test={execution=n}}}}
          end}
        """+Path(__file__).with_name('engine').joinpath('finisher.lua').read_text()+"""
        tick=updateFinisher
        equip=prepareFinisher
        """)

    def test_no_action_without_real_touch(self):
        self.vm.execute("""
         for i=1,5 do assert(tick(true)=='MeleeButton-ready') end
         assert(#events==0)
         press('touchbegin',11,true)
         press('touchbegin',12,true)
         press('touchend',12,true)
         assert(#events==1 and events[1].id==11 and events[1].name=='touchbegin')
         assert(tick(true)=='MeleeButton-pressed')
         press('touchend',11,true)
         assert(#events==2 and events[2].name=='touchend' and events[2].inside)
         assert(tick(true)~='attacker')
         flags.isInExecutionAsAttacker=true
         assert(tick(true)=='attacker' and visible==nil)
        """)

    def test_hint_required_and_pause_releases(self):
        self.vm.execute("""
         flags.executionHintEnabled=false;tick(true)
         assert(not visible)
         flags.executionHintEnabled=true
         tick(false);assert(not visible)
         tick(true);press('touchbegin',1,true)
         menu={};tick(true)
         assert(not visible and #events==2 and not events[2].inside)
         menu=nil;tick(true);assert(visible)
         flags.executionHintEnabled=false;press('touchbegin',1,true)
         assert(#events==2)
         tick(true);assert(not visible)
        """)

    def test_prefer_native_execution_widget(self):
        self.vm.execute("""
         supportCommands()
         melee.next=nativeButton('ExecutionButton')
         assert(tick(true)=='ExecutionButton-ready')
         press('touchbegin',1,true)
         assert(events[1].target==melee.next)
         press('touchcancel',1,true)
         assert(#events==2 and not events[2].inside and #commands==0)
        """)

    def test_unavailable_widget_or_model(self):
        self.vm.execute("""
         root.first=nativeButton('ShootButton')
         assert(tick(true)=='no-button' and not visible)
         flags.executionHintEnabled=nil
         assert(tick(true)=='no-model-no-button' and not visible)
         LUI.DataSourceInControllerModel={new=function(k)
          assert(k:find('cg.player.',1,true))
          return flag(k:sub(11))
         end}
         flags.executionHintEnabled=true
         root.first=melee
         tick(false)
         DataSources=nil
         assert(tick(true)=='MeleeButton-ready')
        """)

    def test_hold_cancel_timeout(self):
        self.vm.execute("""
         tick(true);press('touchbegin',3,true)
         for i=1,120 do tick(true) end
         assert(#events==2 and events[2].name=='touchend' and not events[2].inside)
         press('touchend',3,true);assert(#events==2)
         state.combat={over=true}
         tick(true);assert(not visible)
        """)

    def test_fallback_requires_real_eligible_touch(self):
        self.vm.execute("""
         supportCommands()
         root.first=nil
         flags.executionHintEnabled=false
         assert(tick(true)=='waiting-melee-cmd' and not visible)
         flags.executionHintEnabled=true
         for i=1,20 do assert(tick(true)=='melee-cmd-ready') end
         state.localHost=false
         press('touchbegin',4,true)
         state.localHost=true
         press('touchbegin',4,false)
         assert(#commands==0)
         press('touchbegin',4,true)
         press('touchbegin',5,true)
         press('touchend',5,true)
         assert(#commands==1 and commands[1]=='+melee')
         press('touchend',4,true)
         assert(#commands==2 and commands[2]=='-melee')
         assert(tick(true)=='melee-cmd-released')
         press('touchbegin',4,true)
         timers[1].onComplete()
         assert(#commands==3)
         timers[2].onComplete()
         assert(#commands==4 and commands[4]=='-melee')
        """)

    def test_fallback_cancel_release_and_focus_loss(self):
        self.vm.execute("""
         supportCommands()
         root.first=nil
         tick(true)
         for _,ev in ipairs({'touchmove','touchcancel','touchleave','lose_focus',
                            'lost_focus','popup_active','visibility_changed'}) do
          commands={}
          press('touchbegin',5,true)
          press(ev,5,false)
          press('touchend',5,true)
          assert(#commands==2 and commands[1]=='+melee' and commands[2]=='-melee')
         end
         commands={}
         reject=true
         press('touchbegin',6,true)
         assert(tick(true)=='melee-cmd-input-error')
         assert(#commands==2 and commands[2]=='-melee')
        """)

    def test_fallback_stops_when_hint_or_game_ends(self):
        self.vm.execute("""
         supportCommands()
         root.first=nil
         for _,leave in ipairs({
           function() flags.executionHintEnabled=false end,
           function() flags.isInExecutionAsAttacker=true end,
           function() flags.isInExecution=true end,
           function() state.inMatch=false end,
           function() state.localHost=false end,
           function() LUI.primaryRoot=nil end,
           function() menu={} end
         }) do
          tick(false)
          commands={}
          flags={executionHintEnabled=true}
          state.inMatch=true;state.localHost=true
          LUI.primaryRoot=root;menu=nil
          tick(true);press('touchbegin',1,true)
          leave()
          tick(true)
          assert(#commands==2 and commands[2]=='-melee' and not visible)
         end
        """)

    def test_late_native_button_supersedes_command(self):
        self.vm.execute("""
         supportCommands()
         root.first=nil
         assert(tick(true)=='melee-cmd-ready')
         root.first=melee
         press('touchbegin',1,true)
         press('touchend',1,true)
         assert(#events==2 and #commands==0)
        """)

    def test_delayed_hud_after_loadout(self):
        self.vm.execute("""
         supportCommands()
         root.first=nil
         flags.executionHintEnabled=false
         assert(tick(true)=='waiting-melee-cmd')
         root.first=nativeButton('ExecutionButton')
         for i=1,35 do tick(true) end
         assert(state.finisher=='waiting-ExecutionButton')
         assert(not visible and #commands==0 and #events==0)
        """)

    def test_replace_target_before_press(self):
        self.vm.execute("""
         assert(tick(true)=='MeleeButton-ready')
         local current=nativeButton('ExecutionButton')
         root.first=current
         press('touchbegin',6,true)
         assert(events[1].target==current)
         root.first=melee
         visible.m_eventHandlers.touchend(visible,{inside=true})
         assert(events[2].target==current and events[2].id==6)
         assert(events[2].x==1270 and events[2].y==602)
        """)

    def test_failed_model_rebind_and_real_false(self):
        self.vm.execute("""
         DataSources.inGame.player.executionHintEnabled=nil
         local tries=0
         LUI.DataSourceInControllerModel={new=function(k)
           if k~='cg.player.executionHintEnabled' then return nil end
           tries=tries+1
           if tries==1 then return nil end
           return {GetValue=function()return true end}
         end}
         tick(true);assert(not visible)
         for i=1,35 do tick(true) end
         assert(visible and tries==2)
         flags.executionHintEnabled=false
         DataSources.inGame.player.executionHintEnabled=flag('executionHintEnabled')
         tick(true);assert(not visible)
        """)

    def test_only_fill_missing_matching_loadout(self):
        self.vm.execute("""
         assert(equip(false)==0)
         state.inMatch=false
         assert(equip(false)==1 and inventory[4]==27 and inventory[7]==0)
         assert(equip(true)==1 and inventory[7]==10)
         inventory[4]=10;assert(equip(false)==0 and inventory[4]==10)
         inventory[4]=99;assert(equip(false)==0 and inventory[4]==99)
         inventory[4]=nil;inventory[3]=40;assert(equip(false)==0 and not inventory[4])
         inventory[3]=27;inventory[4]=0
         choices[#choices+1]={lootIndex=0}
         assert(equip(false)==0 and inventory[4]==0)
         inventory[4]=nil;isLocal=false
         assert(equip(false)==0 and not inventory[4])
        """)

    def test_early_hud_probe_recovers_late_execution_button_without_per_frame_scan(self):
        self.vm.execute("""
         supportCommands()
         flags.executionHintEnabled=false
         root.first=nil
         scans=0
         local origFirst=root.getFirstChild
         root.getFirstChild=function(e) scans=scans+1; return origFirst(e) end
         state.iter=1
         assert(tick(true)=='waiting-melee-cmd' and not visible and scans==1)
         local exec=nativeButton('ExecutionButton')
         melee.alpha=1; exec.alpha=1
         melee.next=exec
         root.first=melee
         for i=2,29 do
          state.iter=i
          assert(tick(true)=='waiting-melee-cmd' and not visible)
         end
         assert(scans==1)
         state.iter=30
         assert(tick(true)=='waiting-ExecutionButton' and not visible and scans==2)
         -- Constant iter must not trigger per-frame full-tree scans.
         for i=1,29 do
          assert(tick(true)=='waiting-ExecutionButton' and not visible)
         end
         assert(scans==2 and #events==0 and #commands==0)
         assert(tick(true)=='waiting-ExecutionButton' and scans==3)
         flags.executionHintEnabled=true
         assert(tick(true)=='ExecutionButton-ready' and visible)
         press('touchbegin',1,true)
         press('touchend',1,true)
         assert(#events==2 and events[1].target==exec and events[2].target==exec and #commands==0)
        """)

    def test_late_execution_button_upgrades_cached_melee_button(self):
        self.vm.execute("""
         assert(tick(true)=='MeleeButton-ready' and visible)
         local exec=nativeButton('ExecutionButton')
         melee.next=exec
         -- Real touch upgrades immediately without waiting for periodic rescan.
         press('touchbegin',1,true)
         assert(tick(true)=='ExecutionButton-pressed')
         press('touchend',1,true)
         assert(#events==2 and events[1].target==exec and events[2].target==exec)
         -- Periodic bounded scan also upgrades MeleeButton -> ExecutionButton without touch.
         melee.next=nil
         tick(false)
         scans=0
         local origFirst=root.getFirstChild
         root.getFirstChild=function(e) scans=scans+1; return origFirst(e) end
         state.iter=1
         assert(tick(true)=='MeleeButton-ready' and scans==1)
         melee.next=exec
         for i=1,29 do
          assert(tick(true)=='MeleeButton-ready')
         end
         assert(scans==1)
         assert(tick(true)=='ExecutionButton-ready' and scans==2)
        """)

    def test_respawn_replaces_or_invalidates_cached_widget_and_root(self):
        self.vm.execute("""
         local exec1=nativeButton('ExecutionButton')
         root.first=exec1
         assert(tick(true)=='ExecutionButton-ready' and visible)
         -- Respawn replaces ExecutionButton in HUD tree while old widget keeps handlers.
         local exec2=nativeButton('ExecutionButton')
         root.first=exec2
         press('touchbegin',7,true)
         press('touchend',7,true)
         assert(#events==2 and events[1].target==exec2 and events[2].target==exec2)
         -- In-place invalidation of cached widget triggers immediate rebind on next tick.
         exec2.m_eventHandlers={}
         local exec3=nativeButton('FinishingMoveButton')
         root.first=exec3
         assert(tick(true)=='FinishingMoveButton-released')
         press('touchbegin',8,true)
         press('touchend',8,true)
         assert(#events==4 and events[3].target==exec3 and events[4].target==exec3)
         -- Complete widget loss without command fallback clears stale overlay button.
         exec3.m_eventHandlers={}
         root.first=nil
         assert(tick(true)=='no-button' and not visible)
         -- Swapping HUD root object on respawn resets cache and remounts on new root.
         local exec4=nativeButton('ExecutionButton')
         root.first=exec4
         state.iter=30
         assert(tick(true)=='ExecutionButton-ready' and visible)
         press('touchbegin',9,true)
         assert(#events==5 and events[5].target==exec4)
         local oldVisible=visible
         local visible2=nil
         local hud2=obj('HUD2')
         hud2.addElement=function(e,b)
          visible2=b
          b.RemoveFromParent=function(self) if visible2==self then visible2=nil end end
         end
         hud2.Wait=root.Wait
         local exec5=nativeButton('ExecutionButton')
         hud2.first=exec5
         root=hud2; LUI.primaryRoot=hud2
         assert(tick(true)=='ExecutionButton-ready' and not visible and visible2)
         assert(#events==5)
         -- Orphaned button on old root ignores touch events.
         oldVisible.m_eventHandlers.touchbegin(oldVisible,{id=10,inside=true,time=200,x=1,y=1})
         assert(#events==5)
         visible=visible2
         press('touchbegin',10,true)
         press('touchend',10,true)
         assert(#events==7 and events[6].target==exec5 and events[7].target==exec5)
         -- Menu transition during respawn resets early probe state.
         supportCommands()
         flags.executionHintEnabled=false
         root.first=nil
         assert(tick(false)=='idle' and not visible2)
         assert(tick(true)=='waiting-melee-cmd' and not visible2)
         menu={}; assert(tick(true)=='idle')
         root.first=exec5; menu=nil
         assert(tick(true)=='waiting-ExecutionButton')
        """)

    def test_missing_or_failing_data_source_retries_without_poisoning_cache(self):
        self.vm.execute("""
         -- Missing DataSources and missing ControllerModel must not poison cache with false.
         DataSources=nil
         LUI.DataSourceInControllerModel=nil
         assert(tick(true)=='no-model-MeleeButton' and not visible)
         LUI.DataSourceInControllerModel={new=function(k)
          assert(k:find('cg.player.',1,true))
          return flag(k:sub(11))
         end}
         assert(tick(true)=='MeleeButton-ready' and visible)
         -- Throwing ControllerModel.new must also retry once ready without tick(false).
         tick(false)
         local failNew=true
         LUI.DataSourceInControllerModel={new=function(k)
          if failNew then error('model unavailable') end
          return flag(k:sub(11))
         end}
         assert(tick(true)=='no-model-MeleeButton' and not visible)
         failNew=false
         assert(tick(true)=='MeleeButton-ready' and visible)
         -- Cached ControllerModel whose GetValue later throws must rebind seamlessly.
         tick(false)
         local broken=false
         local version=1
         LUI.DataSourceInControllerModel={new=function(k)
          local key=k:sub(11)
          local v=version
          return {GetValue=function()
           if v==1 and broken then error('stale controller model') end
           return flags[key]
          end}
         end}
         assert(tick(true)=='MeleeButton-ready' and visible)
         broken=true; version=2
         assert(tick(true)=='MeleeButton-ready' and visible)
         -- DataSources.inGame.player remains preferred; its false is never overridden by ControllerModel true.
         DataSources={inGame={player={
          executionHintEnabled={GetValue=function() return false end},
          isInExecution={GetValue=function() return false end},
          isInExecutionAsAttacker={GetValue=function() return false end}
         }}}
         LUI.DataSourceInControllerModel={new=function()
          return {GetValue=function() return true end}
         end}
         assert(tick(true)=='waiting-MeleeButton' and not visible)
         -- Missing secondary flag (isInExecutionAsVictim) retries when ControllerModel appears later.
         tick(false)
         DataSources={inGame={player={
          executionHintEnabled={GetValue=function() return true end},
          isInExecution={GetValue=function() return false end},
          isInExecutionAsAttacker={GetValue=function() return false end}
         }}}
         LUI.DataSourceInControllerModel=nil
         assert(tick(true)=='MeleeButton-ready' and visible)
         LUI.DataSourceInControllerModel={new=function(k)
          if k=='cg.player.isInExecutionAsVictim' then
           return {GetValue=function() return true end}
          end
          return {GetValue=function() return false end}
         end}
         assert(tick(true)=='waiting-MeleeButton' and not visible)
         -- Silently-nil cached ControllerModel recovers on bounded periodic retry.
         tick(false)
         DataSources=nil
         local returnNil=true
         LUI.DataSourceInControllerModel={new=function(k)
          local snapNil=returnNil
          local key=k:sub(11)
          return {GetValue=function()
           if snapNil then return nil end
           return flags[key]
          end}
         end}
         assert(tick(true)=='no-model-MeleeButton' and not visible)
         returnNil=false
         for i=1,29 do assert(tick(true)=='no-model-MeleeButton' and not visible) end
         -- 30th tick clears stale nil source and rebinds; next tick becomes ready.
         assert(tick(true)=='waiting-MeleeButton')
         assert(tick(true)=='MeleeButton-ready' and visible)
        """)

    def test_attacker_end_resets_stale_cache_and_touch_clears_vanished_widget(self):
        self.vm.execute("""
         assert(tick(true)=='MeleeButton-ready' and visible)
         press('touchbegin',1,true)
         press('touchend',1,true)
         assert(tick(true)=='MeleeButton-released')
         flags.isInExecutionAsAttacker=true
         assert(tick(true)=='attacker' and not visible)
         -- Execution ends while HUD swapped in ExecutionButton and hint stays true.
         local exec=nativeButton('ExecutionButton')
         root.first=exec
         flags.isInExecutionAsAttacker=false
         assert(tick(true)=='ExecutionButton-ready' and visible)
         -- If widget vanishes before periodic rescan and no command exists, touch clears dead button.
         root.first=nil
         press('touchbegin',2,true)
         assert(#events==2 and not visible)
         assert(tick(true)=='no-button' and not visible)
        """)


if __name__ == '__main__':
    unittest.main()

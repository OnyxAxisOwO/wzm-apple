"""Offline settings navigation and 1-based mobile graphics tests."""
from pathlib import Path
import unittest
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime=None
ENGINE=Path(__file__).parent/'engine'

@unittest.skipIf(LuaRuntime is None,"requires lupa.lua51")
class Settings(unittest.TestCase):
    def setUp(self):
        self.vm=LuaRuntime(unpack_returned_tuples=True)
        self.vm.execute("""
            state={ready=true,controls={version=1,quality=2,fps=120,full=1}}
            ProjectWZMMatchStart={phase='idle'}
            ProjectWZMLocalCustomization={}
            isLocal=true
            page={name='PanelView',menu={},onTop=true}
            function offline() return isLocal end
            function ProjectWZMSetLocalMode() isLocal=true end
            function topMenu() return page end
            calls={}
            LUI={FlowManager={RequestAddMenu=function(name, ...)
              calls[#calls+1]=name
              return 17,29
            end}}
            CONDITIONS={InGame=function()return false end}
            """+(ENGINE/'settings.lua').read_text()+'\n'+(ENGINE/'mobile.lua').read_text()+"""
            step=function(name,times)
              page.name=name
              for i=1,times do settingsStep(page) end
            end
            step('PanelView',1)
            request=LUI.FlowManager.RequestAddMenu
            apply=applyVideo
            applyLive=matchFrameRate
            fire=manualFire
            stat=statTick
        """)
    def test_returns_before_open(self):
        self.vm.execute("""
            request('MobileSettingsControls',true,0,false,{})
            step('WaitPopup',1)
            step('MainMenuMobile',2)
            assert(#calls==1)
            step('MainMenuMobile',12)
            assert(#calls==2 and calls[2]=='MobileSettingsControls')
        """)
    def test_loading_bounce_and_success(self):
        self.vm.execute("""
            request('MobileSettingsControls',true,0)
            page.opening=true
            step('MobileSettingsControls',1)
            page.opening=false
            request('MainMenuMobile')
            step('MainMenuMobile',4)
            step('MobileSettingsControls',3)
            step('MainMenuMobile',8)
            assert(#calls==3 and calls[3]=='MobileSettingsControls')
            assert(state.pageStatus=='controls-recovered')
        """)
    def test_switch_to_another_screen(self):
        self.vm.execute("""
            request('MobileSettingsControls',true,0)
            request('MobileCustomizationHub')
            step('MainMenuMobile',7)
            assert(#calls==2)
        """)
    def test_back_suspends_retry(self):
        self.vm.execute("""
            request('MobileSettingsGraphics',true,0,false,{})
            step('MobileSettingsGraphics',4)
            step('PanelView',2)
            step('MainMenuMobile',15)
            assert(#calls==1)
        """)
    def test_not_online_or_playing(self):
        self.vm.execute("""
            local a,b=request('Account',true,0)
            assert(a==17 and b==29)
            step('MainMenuMobile',8)
            request('MobileSettingsControls',true,0)
            ProjectWZMMatchStart.phase='loading'
            step('MainMenuMobile',6)
            assert(#calls==2)
        """)
    def test_graphics(self):
        self.vm.execute("""
            local controls={}
            for key,n in pairs({MobileVisualQuality=5,MobileShadowQuality=3,MobileFrameRateCap=4,MobileResolutionMode=3}) do
              local labels={}
              for i=1,n do labels[i]=i end
              controls[key]={v=0,labels=function() return labels end,
                value=function(o)return o.v end,
                action=function(o,c,v) assert(labels[v]);o.v=v end}
            end
            OPTIONS_DATA_GENERATED={options=controls}
            apply('MainMenuMobile')
            assert(state.video=='1/3/3/4')
            state.controls={version=2,quality=0,fps=30,full=0}
            apply('MainMenuMobile')
            assert(state.video=='5/1/1/1')
            state.controls={version=3,quality=1,fps=60,full=0}
            controls.MobileVisualQuality.labels=function() return {'only'} end
            apply('MainMenuMobile')
            assert(state.video=='1/2/2/2')
            -- 3-label A12/A13 devices must map balanced (quality=1) to index 2, not lowest 3.
            controls.MobileVisualQuality.labels=function() return {'low','lowest','vlow'} end
            state.controls={version=4,quality=1,fps=60,full=0}
            apply('MainMenuMobile')
            assert(state.video=='2/2/2/2')
            state.controls={version=5,quality=0,fps=30,full=0}
            apply('MainMenuMobile')
            assert(state.video=='3/1/1/1')
            state.controls={version=6,quality=2,fps=60,full=0}
            apply('MainMenuMobile')
            assert(state.video=='1/3/2/2')
            -- 4-label devices map balanced to 2, ultra low to 4, ultra to 1.
            controls.MobileVisualQuality.labels=function() return {'a','b','c','d'} end
            state.controls={version=7,quality=1,fps=60,full=0}
            apply('MainMenuMobile')
            assert(state.video=='2/2/2/2')
        """)
    def test_match_cap(self):
        self.vm.execute("""
            local writes=0
            local opt={v=1,labels=function()return {'a','b','c','d'} end,
                value=function(o)return o.v end,
                action=function(o,c,v)o.v=v;writes=writes+1 end}
            OPTIONS_DATA_GENERATED={options={MobileFrameRateCap=opt}}
            state.inMatch=true
            state.localHost=false
            applyLive()
            assert(writes==0)
            state.localHost=true
            applyLive()
            assert(writes==1 and opt.v==4)
            opt.v=1
            for i=1,60 do applyLive() end
            assert(writes==2 and opt.v==4)
            state.controls={version=2,fps=30}
            applyLive()
            assert(writes==3 and opt.v==1)
            opt.labels=function()return {'a','b'} end
            state.controls={version=3,fps=120}
            applyLive()
            assert(writes==4 and opt.v==2)
        """)

    def test_uncapped_uses_last_supported_option(self):
        self.vm.execute("""
            local opt={v=1,labels=function()return {1,2,3,4} end,
                value=function(o)return o.v end,action=function(o,c,v)o.v=v end}
            OPTIONS_DATA_GENERATED={options={MobileFrameRateCap=opt}}
            state.controls.fps=0
            apply('MainMenuMobile')
            assert(opt.v==4)
        """)

    def test_fire_preferences_and_match_reset(self):
        self.vm.execute("""
            local function pref(v)
              return {v=v,labels=function() return {1,2,3,4} end,
                value=function(o)return o.v end,action=function(o,c,new)o.v=new end}
            end
            local mode,objects=pref(1),pref(3)
            OPTIONS_DATA_GENERATED={options={AutoFireMobile=mode,AutoFireOnObjectsMobile=objects}}
            isLocal=false
            fire(false)
            assert(mode.v==1 and objects.v==3)
            isLocal=true
            fire(false)
            assert(state.fireMode=='3/4' and mode.v==3 and objects.v==4)
            mode.v=1;state.inMatch=true
            fire(true);assert(mode.v==1)
            state.localHost=true
            fire(true);assert(mode.v==3)
        """)

    def test_quick_melee_is_boolean_and_local_only(self):
        self.vm.execute("""
            local toggle={type='ToggleButton',profileOption='autoMeleeTouch'}
            local value=true
            local writes=0
            local function apply(o,c,v)
              assert(o==toggle and c==0 and v==false)
              value=v;writes=writes+1
            end
            OPTIONS_DATA_GENERATED={options={AutoMeleeMobile=toggle}}
            OPTIONS={GetOptionDvarOrProfileDataGetter=function(o)
              return function(c) assert(c==0);return value end
            end,GetOptionDvarOrProfileDataSetter=function(o)
              return function(...) return apply(...) end
            end}
            state.inMatch=true; state.localHost=false
            fire(true);assert(writes==0)
            state.localHost=true
            for i=1,40 do fire(true) end
            assert(value==false and state.melee=='manual' and writes==1)
            state.firePhase=nil;value=1
            fire(true);assert(writes==1 and state.melee=='unknown')
            state.firePhase=nil;toggle.profileOption='anotherKey';value=true
            fire(true);assert(value and writes==1)
        """)

    def test_stat_tick_throttles_and_avoids_double_count_on_restart(self):
        self.vm.execute("""
            local now=1000
            local origTime=os.time
            os.time=function() return now end
            WZM_CFG={stat_matches=5,stat_wins=0,stat_losses=0,stat_kills=0,stat_deaths=0,stat_assists=0,stat_score=0,stat_time=100,stat_best=0}
            local saves=0
            function setting(k,v)
              if WZM_CFG[k]~=v then WZM_CFG[k]=v; saves=saves+1 end
            end
            local over=false
            local kills=0
            DataSources={inGame={
              MP={match={
                matchOver={GetValue=function() return over end},
                teamScoreFriendly={GetValue=function() return 10 end},
                teamScoreEnemy={GetValue=function() return 5 end}
              }},
              player={activeTeamCount={GetValue=function() return 2 end}}
            }}
            GameX={GetPlayerScoreInfoAtRankForGameMode=function(side,rank)
              if side==0 and rank==1 then return {isLocalPlayer=true,name='iosuser',kills=kills,deaths=0,assists=0,score=kills*100} end
            end}
            state.controls={version=1,counted=0}
            -- Warm up 40 steps; first flush occurs at step 41.
            for i=1,41 do stat() end
            assert(WZM_CFG.stat_matches==6)
            local afterFirst=saves
            -- Advancing 1s for 25s without kills must NOT spam profile saves.
            for s=1,25 do
              now=now+1
              for t=1,5 do stat() end
            end
            assert(saves==afterFirst)
            -- Crossing 30s triggers one periodic flush.
            now=now+6
            for t=1,5 do stat() end
            assert(saves>afterFirst and WZM_CFG.stat_matches==6)
            -- Simulated mid-match LUI_Restart: state.combat cleared, host passes counted=1 -> must NOT double-count stat_matches.
            state.combat=nil
            state.controls={version=1,counted=1}
            for i=1,41 do stat() end
            assert(WZM_CFG.stat_matches==6)
            os.time=origTime
        """)

"""Check the offline playlist handoff independently of the iOS renderer."""
from pathlib import Path
import unittest
try:
    from lupa.lua51 import LuaRuntime
except ImportError:
    LuaRuntime = None


@unittest.skipIf(LuaRuntime is None, "requires lupa.lua51")
class BattleRoyale(unittest.TestCase):
    def setUp(self):
        self.vm = LuaRuntime(unpack_returned_tuples=True)
        self.vm.execute("""
            local online=false
            local function offline() return not online end
            function connect() online=true end
            match={mode="br",phase="loading",brRules={{"teamSize",2},{"allowArmor",true}}}
            match.cancel=function() match.phase='idle';return true end
            current={teamSize=2,allowArmor=true}
            writes=0
            function read(group,key) assert(group=='commonOption');return current[key] end
            function write(group,key,value)
             assert(group=='commonOption')
             current[key]=value
             writes=writes+1
            end
        """ + (Path(__file__).parent/'engine'/'rebirth.lua').read_text() + """
            check=function()return verifyBRRules(match,read,write) end
            cancel=function()cancelBRSetup(match,'teamSize') end
            setup=setupRebirth
        """)

    def test_valid_rules_unchanged(self):
        self.vm.execute("assert(check()); assert(writes==0)")

    def test_only_repair_changed_field(self):
        self.vm.execute("""
            current.allowArmor=false
            local ok,n=check()
            assert(ok and n==1 and current.allowArmor and writes==1)
        """)

    def test_no_guess_when_unreadable(self):
        self.vm.execute("""
            current.teamSize=nil
            local ok,field=check()
            assert(not ok and field=='teamSize' and writes==0)
        """)

    def test_verify_repair(self):
        self.vm.execute("""
            current.teamSize=1
            write=function() writes=writes+1 end
            local ok,field=check()
            assert(not ok and field=='teamSize' and writes==1)
        """)

    def test_inactive_or_live_match(self):
        self.vm.execute("""
            current.teamSize=1
            match.started=true
            assert(not check())
            cancel();assert(match.phase=='loading')
            match.started=nil;match.phase='idle'
            assert(not check())
            match.phase='loading';connect()
            assert(not check() and writes==0)
        """)

    def test_recover_to_lobby(self):
        self.vm.execute("""
            cancel()
            assert(match.phase=='idle' and match.ruleStatus=='failed-teamSize')
        """)

    def test_skip_multiplayer_or_missing_recipe(self):
        self.vm.execute("""
            match.mode='war'
            assert(not check())
            match.mode='br';match.brRules=nil
            assert(not check() and writes==0)
        """)

    def test_verdansk_bots_and_mode(self):
        self.vm.execute("""
            WZM_CFG={last_map='mp_mgl_verdansk',saved_squad=3,lab_bots_mp=11,
                     lab_bots_rebirth=48,lab_bots_verdansk=31,lab_br_resurgence=1}
            function setting(k,v) WZM_CFG[k]=v end
        """ + (Path(__file__).parent/'engine'/'matches.lua').read_text() + """
            local lab={}
            initChoices(lab)
            updateChoices(lab)
            assert(lab.brResurgence==0 and WZM_CFG.lab_br_resurgence==1)
            assert(selectedBots(lab)==29)
            for n=1,4 do assert(math.ceil((verdanskLimit(n)+1)/n)*n<=32) end
            lab.selectedMap='mp_mgl_escape4'
            assert(selectedBots(lab)==48)
            lab.selectedMap='mp_mgl_rust'
            assert(selectedBots(lab)==11)
            -- ELITE BR difficulty (4) persists on Verdansk and Rebirth; Verdansk stays on Classic BR (0).
            WZM_CFG.lab_br_difficulty=4
            WZM_CFG.lab_br_resurgence=1
            lab={}
            initChoices(lab)
            lab.selectedMap='mp_mgl_verdansk'
            updateChoices(lab)
            assert(lab.brDifficulty==4 and lab.brResurgence==0 and WZM_CFG.lab_br_resurgence==1)
            lab.selectedMap='mp_mgl_escape4'
            lab.brResurgence=1
            updateChoices(lab)
            assert(lab.brDifficulty==4 and lab.brResurgence==1 and WZM_CFG.lab_br_resurgence==1)
            -- Verdansk Rumble (2) persists across updates and allows 31 bots even with squadSize=3.
            lab.selectedMap='mp_mgl_verdansk'
            lab.squadSize=3
            lab.botsVerdansk=31
            lab.brResurgence=2
            updateChoices(lab)
            assert(lab.brResurgence==2 and WZM_CFG.lab_br_resurgence==2)
            assert(brModeTitle(lab)=='混战模式' and verdanskMax(lab)==31 and selectedBots(lab)==31)
            -- Reloading on Verdansk with saved Rumble keeps Rumble (2).
            local lab2={}
            initChoices(lab2)
            updateChoices(lab2)
            assert(lab2.selectedMap=='mp_mgl_verdansk' and lab2.brResurgence==2 and WZM_CFG.lab_br_resurgence==2)
            -- Switching from Verdansk Rumble (2) to Rebirth normalizes to Resurgence (1), never leaving 2.
            lab2.selectedMap='mp_mgl_escape4'
            updateChoices(lab2)
            assert(lab2.brResurgence==1 and brModeTitle(lab2)=='复生模式')
            -- Switching from Verdansk Rumble (2) -> MP map -> back to Verdansk preserves Rumble (2).
            WZM_CFG.last_map='mp_mgl_verdansk'
            WZM_CFG.lab_br_resurgence=2
            local lab4={}
            initChoices(lab4)
            lab4.selectedMap='mp_mgl_crash2'
            updateChoices(lab4)
            assert(WZM_CFG.lab_br_resurgence==2)
            lab4.selectedMap='mp_mgl_verdansk'
            updateChoices(lab4)
            assert(lab4.brResurgence==2 and brModeTitle(lab4)=='混战模式')
            -- Switching from Verdansk Rumble (2) back to Verdansk Classic (0) persists 0.
            WZM_CFG.last_map='mp_mgl_verdansk'
            WZM_CFG.lab_br_resurgence=2
            local lab3={}
            initChoices(lab3)
            lab3.brResurgence=0
            updateChoices(lab3)
            assert(lab3.brResurgence==0 and WZM_CFG.lab_br_resurgence==0 and brModeTitle(lab3)=='大逃杀')
        """)

    def test_assembled_lua_unlocks_rumble_and_keeps_all_maps(self):
        import sys
        engine_dir = str(Path(__file__).parent)
        sys.path.insert(0, engine_dir)
        try:
            from engine.menu import assemble
            src = assemble()
        finally:
            sys.path.pop(0)
        self.assertNotIn("ProjectWZMRumbleTest", src)
        self.assertIn("lab_br_resurgence={0,2}", src)
        self.assertIn("混战模式", src)
        self.assertIn("'rumble'", src)
        self.assertIn('{"scoreLimit",300}', src)
        self.assertIn('{"timeLimit",900}', src)
        for map_ref in ("mp_mgl_slaughterhouse", "mp_mgl_rust", "mp_mgl_hardhat",
                        "mp_mgl_crash2", "mp_mgl_escape4", "mp_mgl_verdansk"):
            self.assertIn(map_ref, src)
        self.vm.execute("assert(loadstring(...))", src)

    def test_aircraft_changes_only_on_stale_local_settings(self):
        self.vm.execute("""
            local v={}
            function native() return function(k,x) v[k]=x end end
            function islandDefaults() return 'ready' end
            match.map='mp_mgl_escape4';setup(match)
            assert(next(v)==nil)
            function islandDefaults() return 'refresh' end
            match.map='mp_mgl_verdansk';setup(match)
            assert(v['#x32f5821f46995d1e2']=='ac130_v0' and v['#x30c4a4576c5ca4960']==1)
            match.map='mp_mgl_escape4';setup(match)
            assert(v['#x32f5821f46995d1e2']=='chopper' and v['#x30c4a4576c5ca4960']==0)
            connect();match.map='mp_mgl_verdansk';setup(match)
            assert(v['#x30c4a4576c5ca4960']==0)
        """)

    def test_verdansk_requires_installed_map(self):
        self.vm.execute("""
            packs={}
            function native(t,k)
             assert(k=='54a1c71f3a918166')
             return function()return packs end
            end
        """ + (Path(__file__).parent/'engine'/'resources.lua').read_text() + """
            local lab={resourcesReady=true}
            assert(not verdanskInstalled(lab))
            packs={{type=4,map='other',status=5},{type=4,map='#x043f09a1075a2731e',status=3}}
            assert(not verdanskInstalled(lab))
            packs[2].status=5
            assert(verdanskInstalled(lab))
            lab.resourcesReady=false
            assert(not verdanskInstalled(lab))
        """)

    def test_resources_pause_and_cellular_reset(self):
        self.vm.execute("""
            packs={
              {type=4,index=10,status=3,totalSize=100,downloadedSize=10},
              {type=4,index=11,status=2,totalSize=100,downloadedSize=50},
              {type=4,index=12,status=5,totalSize=100,downloadedSize=100},
              {type=4,index=13,status=0,totalSize=100,downloadedSize=0},
            }
            CDNI={tag='cdni'}
            DownloadManager={tag='dm'}
            calls={}
            function native(t,k)
             if k=='54a1c71f3a918166' then return function() return packs end end
             return function(...)
              calls[#calls+1]={t=t and t.tag or 'nil',k=k,args={...}}
             end
            end
            buttons={}
            function fill() end
            function text() end
            function option(o,id,name,x,y,w,h,sel,act) buttons[id]=act end
        """ + (Path(__file__).parent/'engine'/'resources.lua').read_text() + """
            local o={Wait=function() return {} end}
            local lab={resourcesReady=true,mapOverlay=o}
            showContent(o,nil,lab,function() end)
            -- Pause must disable DownloadManager auto-resume before per-pack 2-arg CDNI pause (skipping 0 and 5).
            buttons.Pause()
            assert(#calls==3)
            assert(calls[1].t=='dm' and calls[1].k=='49c3daa7c502684d' and calls[1].args[1]=='user_pause' and calls[1].args[2]==1)
            assert(calls[2].t=='cdni' and calls[2].k=='eaa122ad0637573f' and calls[2].args[1]==10 and calls[2].args[2]==1)
            assert(calls[3].t=='cdni' and calls[3].k=='eaa122ad0637573f' and calls[3].args[1]==11 and calls[3].args[2]==1)
            -- Pause still works when DownloadManager is absent.
            DownloadManager=nil
            calls={}
            buttons.Pause()
            assert(#calls==2)
            assert(calls[1].k=='eaa122ad0637573f' and calls[1].args[1]==10 and calls[1].args[2]==1)
            assert(calls[2].k=='eaa122ad0637573f' and calls[2].args[1]==11 and calls[2].args[2]==1)
            -- Download must call ResetCellularDecline (0 args) before enqueueing status 0/3 packs.
            calls={}
            buttons.Download()
            assert(#calls==3)
            assert(calls[1].k=='76406a9ded35ddad' and #calls[1].args==0)
            assert(calls[2].k=='d405c27a630cef14' and calls[2].args[1]==10 and calls[2].args[2]==0)
            assert(calls[3].k=='d405c27a630cef14' and calls[3].args[1]==13 and calls[3].args[2]==0)
        """)

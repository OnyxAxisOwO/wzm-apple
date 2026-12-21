#include <assert.h>
#include "engine/MapSteps.h"
int main(void) {
    MapLoad a={0};
    assert(mapReturnedToFront("binding",3,0,0));
    assert(!mapReturnedToFront("binding",0,9,32));
    assert(!mapReturnedToFront("binding",0,2,0));
    assert(!mapReturnedToFront("binding",3,0,1));
    assert(!mapReturnedToFront("wait",3,0,0));
    assert(mapStatus(a,"wait").step==MapIdle);
    assert(mapStatus(a,"ui=nil game=1").step==MapIdle);
    a=mapStatus(a,"match=hosting");
    assert(a.step==MapHost);
    a=mapStatus(a,"match=start members=0");
    assert(a.step==MapPlayers && a.joined==0);
    a=mapStatus(a,"match=loading map=mp_mgl_escape4 members=32 video=0");
    assert(a.joined==32 && a.step==MapPlayers);
    a=mapStatus(a,"wait");
    assert(a.step==MapScene && a.joined==32);
    for(int i=0;i<2000;i++) a=mapStatus(a,"wait");
    assert(a.step==MapScene);
    assert(mapStatus(a,"match=error").step==MapIdle);
    assert(mapStatus(a,"match=idle").step==MapIdle);
    assert(mapStatus(a,"ui=nil game=1").step==MapReady);
    assert(mapStatus(a,"ui=MobileIngameLoadoutSelection").step==MapReady);
    assert(!mapStepCanForce(MapIdle));
    assert(mapStepCanForce(MapHost));
    assert(mapStepCanForce(MapPlayers));
    assert(mapStepCanForce(MapScene));
    assert(!mapStepCanForce(MapReady));
    assert(mapForceShouldReset(MapIdle));
    assert(!mapForceShouldReset(MapHost));
    assert(!mapForceShouldReset(MapPlayers));
    assert(!mapForceShouldReset(MapScene));
    assert(mapForceShouldReset(MapReady));
    assert(!mapForceIsActive(0,0));
    assert(!mapForceIsActive(1,0));
    assert(mapForceIsActive(1,1));
    assert(!mapForceIsActive(2,1));
}

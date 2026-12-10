// Implementation of IVP_Collision_Filter_Coll_Group_Ident (ivp_listener.h): the collision filter
// that compares the objects' group tags.
//
// Retail: Common.dll (Ipion physics), IVP_Collision_Filter_Coll_Group_Ident.

#include "ivp_listener.h"

#include "ivp_real_object.h"

#include <string.h>

// Retail: 0x0634bcb0
IVP_Collision_Filter_Coll_Group_Ident::IVP_Collision_Filter_Coll_Group_Ident(int32_t bInDeleteOnEnvDelete)
    : bDeleteOnEnvDelete(bInDeleteOnEnvDelete)
{
}

// Compares the first 8 bytes of each object's name, its group tag.
// Retail: 0x0634bc60
int32_t IVP_Collision_Filter_Coll_Group_Ident::check_objects_for_collision_detection(IVP_Real_Object* A,
                                                                                     IVP_Real_Object* B)
{
    if (A->name[0] == '\0' || B->name[0] == '\0')
        return 1;
    return strncmp(A->name, B->name, 8) != 0 ? 1 : 0;
}

// Retail's extra null-this test cannot fire through a virtual call.
// Retail: 0x0634bcd0
void IVP_Collision_Filter_Coll_Group_Ident::environment_will_be_deleted(IVP_Environment* /*Env*/)
{
    if (bDeleteOnEnvDelete != 0)
        delete this;
}

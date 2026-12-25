#pragma once
#include <pspgum.h>
#include <math.h>

// The world can zoom and sprint independently of the first-person model.
// Keep the hand in its own projection and restore all three world matrices.
class HeldItemPose
{
public:
    enum Kind { Empty, Block, Item, Chest };

    HeldItemPose(Kind kind, float swayX, float swayY, float swing,
                 float phase = 0.f, float draw = -1.f)
    {
        sceGumMatrixMode(GU_PROJECTION);
        sceGumPushMatrix();
        sceGumLoadIdentity();
        sceGumPerspective(70.0f, 480.0f / 272.0f, 0.05f, 10.0f);
        sceGumMatrixMode(GU_MODEL);
        sceGumPushMatrix();
        sceGumLoadIdentity();
        sceGumMatrixMode(GU_VIEW);
        sceGumPushMatrix();
        sceGumLoadIdentity();

        if(kind == Empty)
            place(0.51f + swayX - 0.35f*swing, -0.40f + swayY, -0.50f,
                  -0.72f - 1.5f*swing, 3.4839f - 0.3f*swing, 0.57f, 0.49f);
        else
        {
            // Right-hand camera space. Keep the existing PSP projection, equip
            // easing and walking bob separate from the model display transform.
            const float rad = 0.01745329252f;
            const bool pulling = draw >= 0.f;
            const float u = pulling ? 0.f : phase;
            const float root = sqrtf(u)*3.14159265f;
            const float arc = u > 0 ? sinf(root) : 0;
            // Pull the resting hand inward and upward on the 480x272 viewport.
            // Use a separate draw anchor so the nocked arrow stays near the reticle.
            ScePspFVector3 hand = {(pulling ? .525f : .46f)+swayX-.4f*arc,
                (pulling ? -.52f : kind==Item ? -.435f : -.37f)+swayY+(u>0?.2f*sinf(2*root):0),
                -.80f-(u>0?.2f*sinf(u*3.14159265f):0)};
            sceGumTranslate(&hand);
            if(pulling)
            {
                const float pull = draw*(draw+2.f)/3.f;
                ScePspFVector3 aim = {-.27857f,.18344f,.15732f};
                sceGumTranslate(&aim);
                sceGumRotateX(-13.935f*rad);
                sceGumRotateY(35.3f*rad);
                sceGumRotateZ(-9.785f*rad);
                ScePspFVector3 back = {0,0,.04f*pull};
                ScePspFVector3 stretch = {1,1,1+.2f*pull};
                sceGumTranslate(&back);
                sceGumScale(&stretch);
                sceGumRotateY(-45*rad);
            }
            else if(u>0)
            {
                sceGumRotateY((45-20*sinf(u*u*3.14159265f))*rad);
                sceGumRotateZ(-20*arc*rad);
                sceGumRotateX(-80*arc*rad);
                sceGumRotateY(-45*rad);
            }
            if(kind==Item)
            {
                // Sprite rows grow downwards on this mesh. Convert Y and Z
                // together so the atlas reads correctly without mirroring.
                place(1.13f/16,3.2f/16,1.13f/16,0,-90*rad,25*rad,.68f);
                sceGumRotateX(180*rad);
            }
            else place(0,0,0,0,(kind==Chest?-45:45)*rad,0,.4f);
        }
    }

    ~HeldItemPose()
    {
        sceGumMatrixMode(GU_VIEW);
        sceGumPopMatrix();
        sceGumMatrixMode(GU_PROJECTION);
        sceGumPopMatrix();
        sceGumMatrixMode(GU_MODEL);
        sceGumPopMatrix();
    }

private:
    HeldItemPose(const HeldItemPose&) = delete;
    HeldItemPose& operator=(const HeldItemPose&) = delete;

    static void place(float x, float y, float z, float rx, float ry, float rz, float size)
    {
        ScePspFVector3 offset = {x, y, z};
        ScePspFVector3 scale = {size, size, size};
        sceGumTranslate(&offset);
        sceGumRotateX(rx);
        sceGumRotateY(ry);
        if(rz != 0.0f) sceGumRotateZ(rz);
        sceGumScale(&scale);
    }
};

#ifndef FALLINGBLOCK_H
#define FALLINGBLOCK_H

#include <Aurora/Math/Vector3.h>

using Aurora::Math::Vector3;

class CraftWorld;

// Java 1.7 EntityFallingBlock: a sand/gravel cube that falls with gravity
// and becomes a block again when it lands.
class FallingBlock
{
public:
    FallingBlock(CraftWorld* world, Vector3 pos, int drawId, int landId);
    ~FallingBlock();

    void Update(float dt);
    void Render();

    Vector3 position;
    Vector3 velocity;
    bool toDestroy;
    int drawId;
    int landId;

private:
    CraftWorld* myWorld;
};

#endif

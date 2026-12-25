#include "SimpleMeshChunk2.h"
#include <Aurora/Graphics/RenderManager.h>
#include <pspgu.h>
#include <pspgum.h>
#include <cstdlib>
#include <cstring>


namespace {
// Mesh buffers the GE may still be reading. Since EndFrame only submits the list and the world
// update runs while the GE draws it, a buffer a section stops using (rebuild, reset, column unload)
// cannot be freed on the spot: it is parked here and released by the frame-retired hook, which
// RenderManager runs once the GE has finished the list. 512 slots cover a whole dimension change
// (every section's two buffers); if even that fills, the GE is waited for and the queue drained.
enum { kDeferredMeshSlots = 512 };
void* gDeferredMeshes[kDeferredMeshSlots];
int gDeferredCount = 0;
bool gDeferredHookInstalled = false;

void FlushDeferredMeshes()
{
	for(int i = 0; i < gDeferredCount; i++)
	{
		if(gDeferredMeshes[i] != NULL)
			free(gDeferredMeshes[i]);
		gDeferredMeshes[i] = NULL;
	}
	gDeferredCount = 0;
}

void DeferMeshFree(void* p)
{
	if(p == NULL)
		return;
	if(!gDeferredHookInstalled)
	{
		Aurora::Graphics::RenderManager::InstancePtr()->SetFrameRetiredHook(FlushDeferredMeshes);
		gDeferredHookInstalled = true;
	}
	if(gDeferredCount >= kDeferredMeshSlots)
	{
		Aurora::Graphics::RenderManager::InstancePtr()->WaitForGe();
		FlushDeferredMeshes();
	}
	gDeferredMeshes[gDeferredCount++] = p;
}

// The shared build scratches. Two slots: a section's opaque and transparent meshes are walked in the
// same pass, so both accumulate simultaneously. Never released between builds -- see SetScratchSlot
// for why the release was the problem. Defined here rather than as members so every section reuses
// the same buffers instead of each finding and freeing its own.
// Packed 16-bit triangle indices: MeshScratch caps vertices at 256 KB (16,384 ChunkPSPVertex),
// so indices always fit in unsigned short and copy straight into meshIndices via memcpy.
struct Tri16 { unsigned short a, b, c; };
typedef char ChunkPSPVertex_size_check[(sizeof(ChunkPSPVertex) == 16) ? 1 : -1];
MeshScratch<ChunkPSPVertex> sScratchVerts[2];
MeshScratch<Tri16> sScratchTris[2];

static inline short PackChunkCoord(float v)
{
	float s = v * 1024.0f;
	return (short)(s >= 0.0f ? (s + 0.5f) : (s - 0.5f));
}

static inline short PackChunkUV(float t)
{
	float s = t * 16384.0f;
	return (short)(s >= 0.0f ? (s + 0.5f) : (s - 0.5f));
}
}

SimpleMeshChunk::SimpleMeshChunk()
{
	trienglesCount = 0;
	meshBytes = 0;
	created = true;
	needUpdate = false;
	periodicallyUpadted = false;
	outOfMemory = false;
	rejectedEmpty = false;
	noFacesCheckedAt = 0;
	surfaceBand = false;
	skinOnly = false;

	// Must be initialised: vert/position subtract this origin from every coordinate they are given and
	// drawChunk adds it back, so an uninitialised value here would be applied twice and move the
	// section. It was previously never set in the constructor and only happened to be written by
	// CreateFullMeshChunk before the first vertex.
	chunkStartX = 0;
	chunkStartY = 0;
	chunkStartZ = 0;

	inFrustum = false;
	mScratchSlot = 0;

	meshVertices = NULL;
	meshIndices = NULL;
}

SimpleMeshChunk::SimpleMeshChunk(int _chunkSize)
{
	trienglesCount = 0;
	meshBytes = 0;
	created = true;
	needUpdate = false;
	periodicallyUpadted = false;
	outOfMemory = false;
	rejectedEmpty = false;
	noFacesCheckedAt = 0;
	surfaceBand = false;
	skinOnly = false;

	chunkStartX = 0;
	chunkStartY = 0;
	chunkStartZ = 0;

	inFrustum = false;
	mScratchSlot = 0;

	meshVertices = NULL;
	meshIndices = NULL;
}

SimpleMeshChunk::~SimpleMeshChunk()
{
	// A section is deleted when its column unloads, in the update, while the last frame's list may
	// still be drawing it.
	DeferMeshFree(meshVertices);
	DeferMeshFree(meshIndices);
	meshVertices = NULL;
	meshIndices = NULL;
}

void SimpleMeshChunk::info(float x,float y,float z,float u,float v,float r,float g,float b)
{

}

void SimpleMeshChunk::vert(float x,float y,float z,float u,float v,float r,float g,float b)
{
    ChunkPSPVertex vertex;

	vertex.u = PackChunkUV(u);
	vertex.v = PackChunkUV(v);
	vertex.color = GU_COLOR(r,g,b,1);
	// Stored relative to this section's own origin in 1/1024-block fixed point (16 bytes/vert vs 24).
	vertex.x = PackChunkCoord(x - (float)chunkStartX);
	vertex.y = PackChunkCoord(y - (float)chunkStartY);
	vertex.z = PackChunkCoord(z - (float)chunkStartZ);
	vertex.pad = 0;

	sScratchVerts[mScratchSlot].push_back(vertex);
}

void SimpleMeshChunk::position(float x,float y,float z)
{
	ChunkPSPVertex vertex;

	// Section-relative, for the same reason as vert above.
	vertex.x = PackChunkCoord(x - (float)chunkStartX);
	vertex.y = PackChunkCoord(y - (float)chunkStartY);
	vertex.z = PackChunkCoord(z - (float)chunkStartZ);
	vertex.pad = 0;
	// The two texture values are the caller's to fill in with textureCoord; they are set here only so
	// the value is never indeterminate.
	vertex.u = 0;
	vertex.v = 0;

	sScratchVerts[mScratchSlot].push_back(vertex);
}

void SimpleMeshChunk::textureCoord(float u,float v)
{
	sScratchVerts[mScratchSlot][sScratchVerts[mScratchSlot].size()-1].u = PackChunkUV(u);
	sScratchVerts[mScratchSlot][sScratchVerts[mScratchSlot].size()-1].v = PackChunkUV(v);
}

void SimpleMeshChunk::colour(float x,float y,float z)
{
	sScratchVerts[mScratchSlot][sScratchVerts[mScratchSlot].size()-1].color = GU_COLOR(x,y,z,1);
}

void SimpleMeshChunk::triangle(int x,int y,int z)
{
    Tri16 tri;
    tri.a = (unsigned short)x;
    tri.b = (unsigned short)y;
    tri.c = (unsigned short)z;

    sScratchTris[mScratchSlot].push_back(tri);
}

int SimpleMeshChunk::currentVertexCount()
{
	return (int)sScratchVerts[mScratchSlot].size();
}

void SimpleMeshChunk::multiplyColourFrom(int start, float rMul, float gMul, float bMul)
{
	if(start < 0)
	{
		start = 0;
	}
	MeshScratch<ChunkPSPVertex>& verts = sScratchVerts[mScratchSlot];
	for(int i = start; i < (int)verts.size(); i++)
	{
		unsigned int c = verts[i].color;
		float r = ((c) & 0xFF) / 255.0f * rMul;
		float g = ((c >> 8) & 0xFF) / 255.0f * gMul;
		float b = ((c >> 16) & 0xFF) / 255.0f * bMul;
		float a = ((c >> 24) & 0xFF) / 255.0f;
		if(r > 1.0f) r = 1.0f;
		if(g > 1.0f) g = 1.0f;
		if(b > 1.0f) b = 1.0f;
		if(r < 0.0f) r = 0.0f;
		if(g < 0.0f) g = 0.0f;
		if(b < 0.0f) b = 0.0f;
		verts[i].color = GU_COLOR(r,g,b,a);
	}
}


// Classify only axis-aligned triangles on planes inside the section.
// An eye outside the whole section can reject the entire away-facing group.
// Unclassified faces are always submitted. Keep translucent ordering intact.
static int FaceGroup(const ChunkPSPVertex& a,const ChunkPSPVertex& b,const ChunkPSPVertex& c)
{
    if(a.x==b.x && a.x==c.x && a.x>=0 && a.x<=16384){
        int n=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y);
        return n==0?6:n>0?0:1;
    }
    if(a.y==b.y && a.y==c.y && a.y>=0 && a.y<=16384){
        int n=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z);
        return n==0?6:n>0?2:3;
    }
    if(a.z==b.z && a.z==c.z && a.z>=0 && a.z<=16384){
        int n=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
        return n==0?6:n>0?4:5;
    }
    return 6;
}

static void GroupFaces(unsigned short* idx, const ChunkPSPVertex* v,const Tri16* tris,unsigned int count)
{
    // Six triangle counts live after the index data in the same allocation.
    // Tri16 scratch is capped at 256 KiB, or at most 43690 triangles.
    unsigned short* totals=idx+3*count;
    unsigned sizes[7]={},offset[7]={};
    for(unsigned i=0;i<count;++i){
        const Tri16& t=tris[i];
        ++sizes[FaceGroup(v[t.a],v[t.b],v[t.c])];
    }
    for(int k=0;k<6;++k){
        totals[k]=(unsigned short)sizes[k];
        offset[k+1]=offset[k]+sizes[k]*3;
    }
    for(unsigned i=0;i<count;++i){
        const Tri16& t=tris[i];
        unsigned& pos=offset[FaceGroup(v[t.a],v[t.b],v[t.c])];
        idx[pos++]=t.a;idx[pos++]=t.b;idx[pos++]=t.c;
    }
}


// Tight bounds over consecutive 96-triangle batches. Preserve alpha order.
// Metadata follows the six existing face counts and lives as long as the index buffer.
enum { batchIndices=288 };
static unsigned extraWords(unsigned n){return 6+6*((n+batchIndices-1)/batchIndices);}
static void buildBounds(unsigned short* idx,const ChunkPSPVertex* v,int n){
    short* dest=(short*)(idx+n+6);
    for(int start=0;start<n;start+=batchIndices,dest+=6){
        int last=start+batchIndices<n?start+batchIndices:n;
        int x=32767,y=x,z=x,X=-32768,Y=X,Z=X;
        for(int i=start;i<last;++i){
            const ChunkPSPVertex& a=v[idx[i]];
            if(a.x<x)x=a.x;
            if(a.y<y)y=a.y;
            if(a.z<z)z=a.z;
            if(a.x>X)X=a.x;
            if(a.y>Y)Y=a.y;
            if(a.z>Z)Z=a.z;
        }
        dest[0]=x;dest[1]=y;dest[2]=z;dest[3]=X;dest[4]=Y;dest[5]=Z;
    }
}
void SimpleMeshChunk::end(bool allowEmpty)
{
	rejectedEmpty = false;
	noFacesCheckedAt = 0;
	ChunkPSPVertex* oldMesh = meshVertices;
	unsigned short* oldIndices = meshIndices;
	const int oldTris = trienglesCount;
	const int oldBytes = meshBytes;
	meshVertices = NULL;
	meshIndices = NULL;
	trienglesCount = 0;
	meshBytes = 0;

	MeshScratch<ChunkPSPVertex>& mVertices = sScratchVerts[mScratchSlot];
	MeshScratch<Tri16>& mTriangle = sScratchTris[mScratchSlot];

	unsigned int triCount = mTriangle.size();
	unsigned int vertCount = mVertices.size();

	// A scratch that ran out mid-section leaves the triangle indices pointing at vertices that were
	// never stored, so the geometry cannot be trusted and must not be drawn. Leaving the section
	// empty is the whole point of this change: it used to abort the game instead (see MeshScratch).
	outOfMemory = false;
	if(mVertices.failed() || mTriangle.failed())
	{
		outOfMemory = true;
		triCount = 0;
		vertCount = 0;
	}

	if(triCount > 0 && vertCount > 0)
	{
		// Indexed geometry: the builder already emits 4 unique vertices + 2 triangles per
		// quad, so keep those vertices as-is and draw through a 16-bit index list. That is
		// 4*24 + 6*2 = 108 bytes per quad instead of 6*24 = 144 for the expanded copy.
		// Sections with more than 65535 vertices cannot be indexed and fall back to the
		// expanded form. Allocation failure (PSP-1000 running dry) leaves the section
		// empty instead of writing through a null pointer.
		if(vertCount <= 65535)
		{
			meshVertices = (ChunkPSPVertex*)memalign(16, vertCount * sizeof(ChunkPSPVertex));
			meshIndices = (unsigned short*)memalign(16, (triCount * 3 + extraWords(triCount * 3)) * sizeof(unsigned short));
			if(meshVertices != NULL && meshIndices != NULL)
			{
				memcpy(meshVertices, mVertices.data(), vertCount * sizeof(ChunkPSPVertex));
				if(mScratchSlot==0 && triCount>=64)
                    GroupFaces(meshIndices,mVertices.data(),mTriangle.data(),triCount);
                else
                    memcpy(meshIndices, mTriangle.data(), triCount * 3 * sizeof(unsigned short));
				buildBounds(meshIndices,meshVertices,triCount*3);
                sceKernelDcacheWritebackInvalidateRange(meshVertices, vertCount * sizeof(ChunkPSPVertex));
				sceKernelDcacheWritebackInvalidateRange(meshIndices, triCount * 3 * sizeof(unsigned short));
				trienglesCount = (int)(triCount * 3);
				meshBytes = (int)(vertCount * sizeof(ChunkPSPVertex) + (triCount * 3 + extraWords(triCount * 3)) * sizeof(unsigned short));
			}
		}
		else
		{
			meshVertices = (ChunkPSPVertex*)memalign(16, (triCount * 3) * sizeof(ChunkPSPVertex));
			if(meshVertices != NULL)
			{
				int vert = 0;
				for(unsigned int i = 0; i < triCount; i++)
				{
					meshVertices[vert++] = mVertices[mTriangle[i].a];
					meshVertices[vert++] = mVertices[mTriangle[i].b];
					meshVertices[vert++] = mVertices[mTriangle[i].c];
				}
				sceKernelDcacheWritebackInvalidateRange(meshVertices, (triCount * 3) * sizeof(ChunkPSPVertex));
				trienglesCount = (int)(triCount * 3);
				meshBytes = (int)((triCount * 3) * sizeof(ChunkPSPVertex));
			}
		}

		if(trienglesCount == 0)
		{
			// out of memory: drop whatever half succeeded
			if(meshVertices != NULL) free(meshVertices);
			if(meshIndices != NULL) free(meshIndices);
			meshVertices = NULL;
			meshIndices = NULL;
			meshBytes = 0;
			outOfMemory = true;
		}
	}

	if(outOfMemory)
	{
		// The new buffer did not fit. Putting the previous mesh back is what keeps the ground
		// on screen; discarding it is how a failed cave build turned the whole view empty.
		// The scratch is released too: clear() would have kept the cave-sized allocation, and
		// that is the block that left the heap at a few hundred KB.
		if(oldMesh != NULL)
		{
			meshVertices = oldMesh;
			meshIndices = oldIndices;
			trienglesCount = oldTris;
			meshBytes = oldBytes;
			oldMesh = NULL;
			oldIndices = NULL;
		}
		mVertices.release();
		mTriangle.release();
	}
	else
	{
		// Reset the counters but KEEP the buffers. This is the difference between a scratch that is
		// re-found on every rebuild and one that is kept: see SetScratchSlot.
		mVertices.clear();
		mTriangle.clear();
	}

	// A rebuild that emitted nothing must not delete geometry that is already being drawn.
	// Walking up to a chunk used to start that rebuild (the column finishing, a neighbour
	// arriving) and the chunk turned into air. A section the world has actually emptied
	// still drops its mesh: the caller passes allowEmpty for that.
	if(!outOfMemory && trienglesCount == 0 && oldTris > 0 && oldMesh != NULL && !allowEmpty)
	{
		meshVertices = oldMesh;
		meshIndices = oldIndices;
		trienglesCount = oldTris;
		meshBytes = oldBytes;
		oldMesh = NULL;
		oldIndices = NULL;
		rejectedEmpty = true;
	}

	if(oldMesh != NULL && oldMesh != meshVertices)
		DeferMeshFree(oldMesh);
	if(oldIndices != NULL && oldIndices != meshIndices)
		DeferMeshFree(oldIndices);

	created = true;
	needUpdate = false;
}

void SimpleMeshChunk::drawChunk(Frustum& view, const Vector3& cameraEye)
{
	if(trienglesCount > 0 && meshVertices != NULL)
    {
		// Put this section's origin back, since vert/position stored everything relative to it.
		//
		// Composed with the world model matrix (which rebases to worldOrigin) the effective translation
		// becomes (chunkStart - cameraPos) -- tens of units for anything on screen, where absolute
		// vertices forced ~2048. That is the whole point: it is the small operand that stops the GE
		// from losing the fractional bits it needs, and it is what removes the wobble during turning.
		// Push/pop rather than load, so the world model matrix survives for the next section. The stack
		// is never more than one deeper than it was on entry.
		sceGumMatrixMode(GU_MODEL);
		sceGumPushMatrix();
		ScePspFVector3 origin = {(float)chunkStartX, (float)chunkStartY, (float)chunkStartZ};
		sceGumTranslate(&origin);
		static const ScePspFVector3 vscale = {32.0f, 32.0f, 32.0f};
		sceGumScale(&vscale);

		if(meshIndices)
        {
            const int fmt=GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_INDEX_16BIT | GU_TRANSFORM_3D;
            const unsigned short* totals=meshIndices+trienglesCount;
            const short* box=(const short*)(totals+6);
            float eye[3]={cameraEye.x-chunkStartX,cameraEye.y-chunkStartY,cameraEye.z-chunkStartZ};
            bool grouped=mScratchSlot==0 && trienglesCount>=192 && sceGuGetStatus(GU_CULL_FACE);
            int first=0,pos=0,k=0,stop=grouped?3*totals[0]:trienglesCount;
            while(pos<trienglesCount){
                while(stop==pos && k<6){
                    ++k;
                    stop=k==6?trienglesCount:stop+3*totals[k];
                }
                int limit=(pos/batchIndices+1)*batchIndices;
                int next=limit<stop?limit:stop;
                bool skip=false;
                if(grouped && k<6){
                    float at=eye[k/2]*1024.0f;
                    skip=(k&1)?at>box[k/2+3]+128:at<box[k/2]-128;
                }
                if(!skip && trienglesCount>batchIndices){
                    const float f=1.0f/1024.0f;
                    skip=view.BoxInFrustum(chunkStartX+box[0]*f-.125f,chunkStartY+box[1]*f-.125f,chunkStartZ+box[2]*f-.125f,
                       chunkStartX+box[3]*f+.125f,chunkStartY+box[4]*f+.125f,chunkStartZ+box[5]*f+.125f)==Frustum::Outside;
                }
                if(skip){
                    if(pos>first)sceGumDrawArray(GU_TRIANGLES,fmt,pos-first,meshIndices+first,meshVertices);
                    first=next;
                }
                pos=next;
                if(pos==limit)box+=6;
            }
            if(trienglesCount>first)sceGumDrawArray(GU_TRIANGLES,fmt,trienglesCount-first,meshIndices+first,meshVertices);
        }
        else
			sceGumDrawArray(GU_TRIANGLES, GU_TEXTURE_16BIT |GU_COLOR_8888|GU_VERTEX_16BIT| GU_TRANSFORM_3D, trienglesCount, 0, meshVertices);

		sceGumPopMatrix();
    }
}

void SimpleMeshChunk::reset()
{
	DeferMeshFree(meshVertices);
	DeferMeshFree(meshIndices);
	meshVertices = NULL;
	meshIndices = NULL;
	trienglesCount = 0;
	meshBytes = 0;
	created = false;
	// The scratch is shared by every section and is what the mesh job is filling right now.
	// Clearing it here used to wipe that job: a column unloading behind the player erased the
	// vertices of the chunk in front, and end() then published the empty scratch over the mesh
	// that was on screen. The next beginRebuild clears it, which is the only place that should.
}

void SimpleMeshChunk::beginRebuild()
{
	created = false;
	// clear() keeps the high-water capacity; release() would throw it away. The buffers are shared,
	// so the first build after a fresh world still grows them, and every build after that does not.
	sScratchVerts[mScratchSlot].clear();
	sScratchTris[mScratchSlot].clear();
	sScratchVerts[mScratchSlot].reserve(2048);
	sScratchTris[mScratchSlot].reserve(1024);
}

#ifndef AURORA_VERTEX_H
#define AURORA_VERTEX_H

#include <Aurora/Math/Vector3.h>

namespace Aurora
{
	namespace Graphics
	{
		class Color
		{
		public:

			Color()
			{
				R = G = B = 0.0f;
			}

			Color(float r,float g,float b)
			{
				R = r;
				G = g;
				B = b;
			}

			float R,G,B;
		};

		class Face
		{
		public:

			Face(Color fColor,int v1,int v2, int v3)
			{
				color = fColor;
				V1 = v1;
				V2 = v2;
				V3 = v3;
			}

			Color color;
			int V1,V2,V3;
		};

		typedef struct
		{
			unsigned int color;
			float x,y,z;
		}__attribute__((packed)) SimplePSPVertex;

        typedef struct
		{
			float x,y,z;
		}__attribute__((packed)) SimplePSPVertex2;

		typedef struct
		{
			float u,v;
			unsigned int color;
			float x,y,z;
		}__attribute__((packed)) CraftPSPVertex;

		// Compact 16-byte section-relative chunk vertex for PSP GE:
		// u,v in 1/16384 units (drawn with sceGuTexScale(2.0f, 2.0f) so 16384/32768*2 = 1.0 exact),
		// x,y,z in 1/1024 block units (drawn with sceGumScale(32,32,32) so 1024/32768*32 = 1.0 exact).
		// Padded to 16 bytes so GU_COLOR_8888 stays 4-byte aligned across vertices.
		typedef struct
		{
			short u, v;
			unsigned int color;
			short x, y, z;
			short pad;
		}__attribute__((packed)) ChunkPSPVertex;

		typedef struct
		{
			float u,v;
			unsigned int color;
			unsigned char x,y,z;
		}__attribute__((packed)) CraftPSPVertex2;

		typedef struct
		{
			float u,v;
			float x,y,z;
		}__attribute__((packed)) TexturesPSPVertex;

		typedef struct
		{
			unsigned short u, v;
			short x, y, z;
		}__attribute__((packed)) TexturesPSPVertex16;

		typedef struct
		{
			unsigned char u, v;
			char x, y, z;
		}__attribute__((packed)) TexturesPSPVertex8;

		struct MorphVertex
		{
			TexturesPSPVertex v0;
			TexturesPSPVertex v1;
		};
	}
}

#endif

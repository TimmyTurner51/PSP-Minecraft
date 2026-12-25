#ifndef SPRITE_H_
#define SPRITE_H_
#include <string>
#include <Aurora/Graphics/Vertex.h>

namespace Aurora
{
	namespace Graphics
	{

		class Sprite
		{
		public:
			Sprite();
			Sprite(const char* filename);
			Sprite(std::string filename, bool constOne);
			Sprite(const char* filename,int startW,int startH,int endW,int endH);
			Sprite(int textureNumer, bool constOne);
			Sprite(int textureNumer);
			Sprite(int textureNumer,int startW,int startH,int endW,int endH);
            Sprite(int textureNumer,int startW,int startH,int endW,int endH, bool obr);
			~Sprite();


            void SetMapPos(int textureNumer,int startW,int startH,int endW,int endH);
			void SetPosition(float x,float y);
			void Scale(float x,float y);
			void NewScale(float x);
			// Scales the quad so it fits inside maxW x maxH, keeping its aspect. Unlike Scale(),
			// which multiplies into the vertices and so compounds if it is called every frame,
			// this always works from the sprite's own pixel size -- safe to call per draw.
			void Fit(float maxW, float maxH);
			void RemoveImage();
			void Draw();
			void DrawLinear();
			void ConstDraw();

			void Alpha(float _alpha);
			void RGB(float _red, float _green, float _blue);

			float GetPositionX();
			float GetPositionY();

			// Which texture this sprite binds. Exposed so a draw site can report the file it is
			// really pointing at -- after a pack switch that is the only way to tell a sprite that
			// holds a stale number from one that holds the right number and draws the wrong pixels.
			int GetImageNumber() const { return imageNumber; }


		private:
			int imageNumber;

			TexturesPSPVertex *vertices;

			float scaleX,scaleY;
			float posX,posY;
			int width,height;

			// 1.0 unless Alpha() says otherwise. Only the Draw paths consult it, and they do so by
			// tinting the texel rather than by the vertex colour, because SetTexture leaves the
			// texture function on REPLACE and that throws the vertex colour away; see Sprite.cpp.
			float alpha = 1.0f;

			void ApplyAlpha(bool tint);
		};

	}

}

#endif

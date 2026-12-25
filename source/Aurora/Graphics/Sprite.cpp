#include <Aurora/Graphics/Sprite.h>
#include <Aurora/Graphics/TextureManager.h>

namespace Aurora
{

	namespace Graphics
	{

		Sprite::Sprite()
		{
			imageNumber = 0;
		}

		TexturesPSPVertex getVertex(float u,float v,float x, float y,float z)
		{
			TexturesPSPVertex vert;
			vert.u = u;
			vert.v = v;
			vert.x = x;
			vert.y = y;
			vert.z = z;
			return vert;
		}

		// Images[number] with the range check that every Sprite constructor needs. A texture number
		// is only ever a guess: TextureHelper::GetTexture returns -1 for art the selected pack does
		// not provide, and GetConstTextureNumber does the same for a missing pack icon. Reading past
		// either end of the vector (or an entry that was never filled in) hands a garbage pointer to
		// the code that reads Width, so an asset that is simply absent used to take the whole game
		// down. Callers treat NULL as "this sprite has nothing to draw".
		static Image* SafeSpriteImage(std::vector<Image*>& images, int number)
		{
			if(number < 0 || number >= (int)images.size())
				return NULL;
			return images[number];
		}

		Sprite::Sprite(const char* filename)
		{
			TextureManager::Instance()->LoadTexture(filename);

			imageNumber = TextureManager::Instance()->GetTextureNumber(filename);

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				// Nothing loaded under this name -- a file the pack does not ship and the base pack
				// does not either, or a pack icon that is absent. Indices are checked here because
				// Images[negative] reads the word in front of the vector's buffer and dereferences
				// it, which is a hard crash; a sprite that is never drawn is a missing picture.
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = 0;
				height = 0;
				return;
			}

			width = img->Width;
			height = img->Height;

			float hPercent = (float)img->Height / (float)img->power2Height;
			float wPercent = (float)img->Width / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(0.0f,0.0f,-img->Width/2,-img->Height/2,0.0f);
				vertices[1] = getVertex(0.0f,hPercent,-img->Width/2, img->Height/2,0.0f);
				vertices[2] = getVertex(wPercent,0.0f,img->Width/2,-img->Height/2,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,img->Width/2, img->Height/2,0.0f);
			}

			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::Sprite(std::string filename, bool constOne)
		{
		    if(constOne)
            {
                TextureManager::Instance()->LoadConstTexture(filename);

                imageNumber = TextureManager::Instance()->GetConstTextureNumber(filename);

                //generate wertices
                vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

                Image *img = SafeSpriteImage(TextureManager::Instance()->ConstImages, imageNumber);
                if(img == NULL)
                {
                    free(vertices);
                    vertices = NULL;
                    imageNumber = -1;
                    width = 0;
                    height = 0;
                    return;
                }

                width = img->Width;
                height = img->Height;

                float hPercent = (float)img->Height / (float)img->power2Height;
                float wPercent = (float)img->Width / (float)img->power2Width;

                if( vertices )
                {
                    vertices[0] = getVertex(0.0f,0.0f,-img->Width/2,-img->Height/2,0.0f);
                    vertices[1] = getVertex(0.0f,hPercent,-img->Width/2, img->Height/2,0.0f);
                    vertices[2] = getVertex(wPercent,0.0f,img->Width/2,-img->Height/2,0.0f);
                    vertices[3] = getVertex(wPercent,hPercent,img->Width/2, img->Height/2,0.0f);
                }

                sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
            }
		}

		Sprite::Sprite(int textureNumer)
		{
			imageNumber = textureNumer;

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = 0;
				height = 0;
				return;
			}

			width = img->Width;
			height = img->Height;

			float hPercent = (float)img->Height / (float)img->power2Height;
			float wPercent = (float)img->Width / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(0.0f,0.0f,-img->Width/2,-img->Height/2,0.0f);
				vertices[1] = getVertex(0.0f,hPercent,-img->Width/2, img->Height/2,0.0f);
				vertices[2] = getVertex(wPercent,0.0f,img->Width/2,-img->Height/2,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,img->Width/2, img->Height/2,0.0f);
			}

			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::Sprite(int textureNumer, bool constOne)
		{
			imageNumber = textureNumer;

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex));
            Image *img;
            if(constOne)
            {
                img = SafeSpriteImage(TextureManager::Instance()->ConstImages, imageNumber);
            }
			else
            {
                img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
            }
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = 0;
				height = 0;
				return;
			}

			width = img->Width;
			height = img->Height;

			float hPercent = (float)img->Height / (float)img->power2Height;
			float wPercent = (float)img->Width / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(0.0f,0.0f,-img->Width/2,-img->Height/2,0.0f);
				vertices[1] = getVertex(0.0f,hPercent,-img->Width/2, img->Height/2,0.0f);
				vertices[2] = getVertex(wPercent,0.0f,img->Width/2,-img->Height/2,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,img->Width/2, img->Height/2,0.0f);
			}

			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::Sprite(const char* filename,int startW,int startH,int endW,int endH)
		{
			TextureManager::Instance()->LoadTexture(filename);

			imageNumber = TextureManager::Instance()->GetTextureNumber(filename);

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = endW;
				height = endH;
				return;
			}

			width = endW;
			height = endH;

			float hstart = (float)startH / (float)img->power2Height;
			float wstart = (float)startW / (float)img->power2Width;
			float hPercent = (float)(startH + endH) / (float)img->power2Height;
			float wPercent = (float)(startW + endW) / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(wstart,hstart,-width/2,-height/2,0.0f);
				vertices[1] = getVertex(wstart,hPercent,-width/2, height/2,0.0f);
				vertices[2] = getVertex(wPercent,hstart,width/2,-height/2,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,width/2, height/2,0.0f);
			}

			//sceKernelDcacheWritebackInvalidateAll();
			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::Sprite(int textureNumer,int startW,int startH,int endW,int endH)
		{
			imageNumber = textureNumer;

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = endW;
				height = endH;
				return;
			}

			width = endW;
			height = endH;

			float hstart = (float)startH / (float)img->power2Height;
			float wstart = (float)startW / (float)img->power2Width;
			float hPercent = (float)(startH + endH) / (float)img->power2Height;
			float wPercent = (float)(startW + endW) / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(wstart,hstart,-width/2,-height/2,0.0f);
				vertices[1] = getVertex(wstart,hPercent,-width/2, height/2,0.0f);
				vertices[2] = getVertex(wPercent,hstart,width/2,-height/2,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,width/2, height/2,0.0f);
			}

			//sceKernelDcacheWritebackInvalidateAll();
			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::Sprite(int textureNumer,int startW,int startH,int endW,int endH, bool obr)
		{
			imageNumber = textureNumer;

			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = endW;
				height = endH;
				return;
			}

			width = endW;
			height = endH;

			float hstart = (float)startH / (float)img->power2Height;
			float wstart = (float)startW / (float)img->power2Width;
			float hPercent = (float)(startH + endH) / (float)img->power2Height;
			float wPercent = (float)(startW + endW) / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(wstart,hstart,0,0,0.0f);
				vertices[1] = getVertex(wstart,hPercent,0,height,0.0f);
				vertices[2] = getVertex(wPercent,hstart,width,0,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,width, height,0.0f);
			}

			//sceKernelDcacheWritebackInvalidateAll();
			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

        void Sprite::SetMapPos(int textureNumer,int startW,int startH,int endW,int endH)
		{
			imageNumber = textureNumer;
            free(vertices);
			//generate wertices
			vertices = (TexturesPSPVertex*)memalign(16, 4 * sizeof(TexturesPSPVertex) );

			Image *img = SafeSpriteImage(TextureManager::Instance()->Images, imageNumber);
			if(img == NULL)
			{
				free(vertices);
				vertices = NULL;
				imageNumber = -1;
				width = endW;
				height = endH;
				return;
			}

			width = endW;
			height = endH;

			float hstart = (float)startH / (float)img->power2Height;
			float wstart = (float)startW / (float)img->power2Width;
			float hPercent = (float)(startH + endH) / (float)img->power2Height;
			float wPercent = (float)(startW + endW) / (float)img->power2Width;

			if( vertices )
			{
				vertices[0] = getVertex(wstart,hstart,0,0,0.0f);
				vertices[1] = getVertex(wstart,hPercent,0,height,0.0f);
				vertices[2] = getVertex(wPercent,hstart,width,0,0.0f);
				vertices[3] = getVertex(wPercent,hPercent,width, height,0.0f);
			}

			//sceKernelDcacheWritebackInvalidateAll();
			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}

		Sprite::~Sprite()
		{
			free(vertices);
		}

		void Sprite::SetPosition(float x,float y)
		{
			posX = x;
			posY = y;
		}

        float Sprite::GetPositionX()
		{
			return posX;
		}

        float Sprite::GetPositionY()
		{
			return posY;
		}

		void Sprite::Scale(float x,float y)
		{
			scaleX = x;
			scaleY = y;

			for(int i=0; i<4; i++)
			{
				vertices[i].x = vertices[i].x * scaleX;
				vertices[i].y = vertices[i].y * scaleY;
			}

		}

		void Sprite::NewScale(float x)
		{
			for(int i=2; i<4; i++)
			{
				vertices[i].x = x;
			}
		}

		// Fits the quad inside a box without compounding, by rebuilding it from width/height --
		// the sprite's own pixel size, which the constructors record and nothing here changes.
		void Sprite::Fit(float maxW, float maxH)
		{
			if(vertices == NULL || width <= 0 || height <= 0 || maxW <= 0.0f || maxH <= 0.0f)
				return;

			float s = maxW / (float)width;
			const float sy = maxH / (float)height;
			if(sy < s)
				s = sy;

			const float halfW = (float)width * s * 0.5f;
			const float halfH = (float)height * s * 0.5f;

			vertices[0].x = -halfW; vertices[0].y = -halfH;
			vertices[1].x = -halfW; vertices[1].y =  halfH;
			vertices[2].x =  halfW; vertices[2].y = -halfH;
			vertices[3].x =  halfW; vertices[3].y =  halfH;

			sceKernelDcacheWritebackInvalidateRange(vertices, 4 * sizeof(TexturesPSPVertex));
		}


		void Sprite::Alpha(float _alpha)
		{
			alpha = _alpha;
			if(alpha < 0.0f)
				alpha = 0.0f;
			if(alpha > 1.0f)
				alpha = 1.0f;
		}

		// TextureManager::SetTexture leaves the texture function on GU_TFX_REPLACE, which replaces the
		// fragment with the texel and so ignores the vertex colour -- including any alpha in it. A
		// sprite that asked for an alpha therefore switches to MODULATE for its own draw and tints the
		// texel by the current colour instead. That only works while the texture is already bound:
		// SetTexture only touches the texture function when the texture number actually changes, so
		// the state has to be put back by hand afterwards, or the next sprite to draw the same texture
		// would inherit MODULATE with a stale colour.
		void Sprite::ApplyAlpha(bool tint)
		{
			if(tint == true)
			{
				sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
				sceGuColor(GU_COLOR(1.0f,1.0f,1.0f,alpha));
			}
			else
			{
				sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGBA);
				sceGuColor(0xFFFFFFFF);
			}
		}

		void Sprite::RGB(float _red, float _green, float _blue)
		{
		}

		void Sprite::Draw()
		{
			if(TextureManager::Instance()->TextureDataLoaded(imageNumber) == false)
				return;

			sceGumPushMatrix();

			ScePspFVector3 loc = {posX,posY,0.0f};
			sceGumTranslate(&loc);

			sceGuEnable(GU_TEXTURE_2D);
			TextureManager::Instance()->SetTexture(imageNumber,GU_NEAREST,GU_NEAREST);

			const bool tinted = (alpha < 1.0f);
			if(tinted == true)
				ApplyAlpha(true);

			sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 4, 0, vertices);

			if(tinted == true)
				ApplyAlpha(false);

			sceGuDisable(GU_TEXTURE_2D);
			sceGumPopMatrix();
		}

        void Sprite::DrawLinear()
		{
			if(TextureManager::Instance()->TextureDataLoaded(imageNumber) == false)
				return;

			sceGumPushMatrix();

			ScePspFVector3 loc = {posX,posY,0.0f};
			sceGumTranslate(&loc);

			sceGuEnable(GU_TEXTURE_2D);
			TextureManager::Instance()->SetTexture(imageNumber,GU_LINEAR,GU_LINEAR);

			const bool tinted = (alpha < 1.0f);
			if(tinted == true)
				ApplyAlpha(true);

			sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 4, 0, vertices);

			if(tinted == true)
				ApplyAlpha(false);

			sceGuDisable(GU_TEXTURE_2D);
			sceGumPopMatrix();
		}

        void Sprite::ConstDraw()
		{
			sceGumPushMatrix();

			ScePspFVector3 loc = {posX,posY,0.0f};
			sceGumTranslate(&loc);

			sceGuEnable(GU_TEXTURE_2D);
			TextureManager::Instance()->SetConstTexture(imageNumber,GU_NEAREST,GU_NEAREST);

			const bool tinted = (alpha < 1.0f);
			if(tinted == true)
				ApplyAlpha(true);

			sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_VERTEX_32BITF|GU_TRANSFORM_3D, 4, 0, vertices);

			if(tinted == true)
				ApplyAlpha(false);

			sceGuDisable(GU_TEXTURE_2D);
			sceGumPopMatrix();
		}

		void Sprite::RemoveImage()
		{
			// Release the pixels, not the entry. TextureManager::RemoveTexture erases from the
			// name list, which slides every later texture down one number -- so freeing a splash
			// screen this way silently renumbered the whole game, and anything already holding a
			// number (every other Sprite, and TextureHelper's resolve cache) started drawing or
			// resolving somebody else's art. Releasing the data frees exactly as much memory and
			// leaves the numbering alone. imageNumber is cleared so this sprite cannot bind the
			// texture it just freed.
			TextureManager::Instance()->ReleaseTextureData(imageNumber);
			imageNumber = -1;
		}

	}

}


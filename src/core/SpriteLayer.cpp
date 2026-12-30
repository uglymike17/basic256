/** Copyright (C) 2006, Ian Paul Larsen.
 **
 **  This program is free software: you can redistribute it and/or modify
 **  it under the terms of the GNU General Public License as published by
 **  the Free Software Foundation, either version 3 of the License, or
 **  (at your option) any later version.
 **
 **  This program is distributed in the hope that it will be useful,
 **  but WITHOUT ANY WARRANTY; without even the implied warranty of
 **  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 **  GNU General Public License for more details.
 **
 **  You should have received a copy of the GNU General Public License
 **  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 **/

#include "SpriteLayer.h"

#include <QPainter>
#include <QPolygon>
#include <QRegion>
#include <QTransform>

#include "AnimatedImage.h"
#include "GraphicsBuffer.h"


SpriteLayer::SpriteLayer(GraphicsBuffer *graphics)
	: graphics(graphics), sprites(NULL), nsprites(0), anyAnimating(false) {
}

void SpriteLayer::startRun() {
	nsprites = 0;
	anyAnimating = false;
}

// SPRITEDIM
void SpriteLayer::dim(int n) {
	// deallocate existing sprites
	clear();
	// create new ones that are not visible, active, and are at origin
	if (n > 0) {
		sprites = new Sprite[n];
		nsprites = n;
		while (n>0) {
			n--;
			sprites[n].image = NULL;
			sprites[n].transformed_image = NULL;
			sprites[n].anim = NULL;
			sprites[n].shown_frame = 0;
			sprites[n].visible = false;
			sprites[n].x = 0;
			sprites[n].y = 0;
			sprites[n].r = 0;
			sprites[n].s = 1;
			sprites[n].position.setRect(0,0,0,0);
			sprites[n].changed=false;
			sprites[n].was_printed = false;
			sprites[n].last_position.setRect(0,0,0,0);
		}
	}
}

// SPRITEPLACE and SPRITEMOVE, with x, y, s, r and o already absolute
void SpriteLayer::place(int n, double x, double y, double s, double r, double o) {
	double img_w, img_h;

	if(sprites[n].s != s || sprites[n].r != r){
		//there is a transformation from the last time
		if (sprites[n].transformed_image) {
			delete sprites[n].transformed_image;
			sprites[n].transformed_image = NULL;
		}
		if(s!=1 || r!=0){
			sprites[n].s = s;
			sprites[n].r = r;
			makeTransformed(n);
			img_w=sprites[n].transformed_image->width();
			img_h=sprites[n].transformed_image->height();
			sprites[n].position.setRect(x-(img_w/2),y-(img_h/2),img_w,img_h);
		}else{
			img_w=sprites[n].image->width();
			img_h=sprites[n].image->height();
			sprites[n].position.setRect(x-(img_w/2),y-(img_h/2),img_w,img_h);
		}
		sprites[n].changed=true;
	}else if(sprites[n].x != x || sprites[n].y != y){
		//there is no transformation from last time but is just a movement
		if(s!=1 || r!=0){
			img_w=sprites[n].transformed_image->width();
			img_h=sprites[n].transformed_image->height();
		}else{
			img_w=sprites[n].image->width();
			img_h=sprites[n].image->height();
		}
		sprites[n].position.moveTo(x-(img_w/2),y-(img_h/2));
		sprites[n].changed=true;
	}
	if(sprites[n].o != o){
		if(o<0) o=0;
		if(o>1) o=1;
		if(sprites[n].o != o)
			sprites[n].changed=true;
	}

	sprites[n].x = x;
	sprites[n].y = y;
	sprites[n].s = s;
	sprites[n].r = r;
	sprites[n].o = o;
}

// the scaled and rotated copy of the picture showing, from its s and r
void SpriteLayer::makeTransformed(int n) {
	if (sprites[n].transformed_image) {
		delete sprites[n].transformed_image;
		sprites[n].transformed_image = NULL;
	}
	QTransform transform = QTransform().translate(sprites[n].image->width()/2, sprites[n].image->height()/2).rotateRadians(sprites[n].r).scale(sprites[n].s,sprites[n].s);;
	sprites[n].transformed_image = new QImage(sprites[n].image->transformed(transform).convertToFormat(QImage::Format_ARGB32_Premultiplied));
}

// release a sprite's pictures and frames
void SpriteLayer::freeContent(int n) {
	if (sprites[n].image) {
		delete sprites[n].image;
		sprites[n].image = NULL;
	}
	if (sprites[n].transformed_image) {
		delete sprites[n].transformed_image;
		sprites[n].transformed_image = NULL;
	}
	if (sprites[n].anim) {
		delete sprites[n].anim;
		sprites[n].anim = NULL;
	}
	sprites[n].shown_frame = 0;
}

void SpriteLayer::clear() {
	// cleanup sprites - release images and deallocate the space
	graphics->spritesimage->fill(Qt::transparent);

	int i;
	if (nsprites>0) {
		for(i=0; i<nsprites; i++) {
			freeContent(i);
		}
		delete[] sprites;
		sprites = NULL;
		nsprites = 0;
		graphics->draw_sprites_flag = false;
	}
	anyAnimating = false;
}

void SpriteLayer::prepareForNewContent(int n) {
	freeContent(n);
	sprites[n].x=0;
	sprites[n].y=0;
	sprites[n].r=0;	// rotate
	sprites[n].s=1;	// scale
	sprites[n].o=1;	// opacity
	sprites[n].visible=false;
	sprites[n].changed=true;
	sprites[n].position.setRect(0,0,0,0);
	//last_position and was_printed remains the same in case we need to clear last position
	refreshAnimating();
}

// SPRITELOAD of a picture with several frames: the sprite owns them from now
// on, and its image is the frame showing (frame 0 to start with)
void SpriteLayer::setAnimation(int n, AnimatedImage *a) {
	if (sprites[n].anim && sprites[n].anim != a) delete sprites[n].anim;
	sprites[n].anim = a;
	sprites[n].shown_frame = a->currentFrame();
	refreshAnimating();
}

AnimatedImage *SpriteLayer::animation(int n) {
	if (!sprites[n].anim && sprites[n].image) {
		// a picture made by SPRITEPOLY, SPRITETEXT or SPRITESLICE, or a file
		// with one frame: play it as a one-frame animation
		AnimatedImage *a = new AnimatedImage();
		a->setSingleFrame(*sprites[n].image);
		sprites[n].anim = a;
		sprites[n].shown_frame = 0;
	}
	return sprites[n].anim;
}

void SpriteLayer::showCurrentFrame(int n) {
	AnimatedImage *a = sprites[n].anim;
	if (!a || !sprites[n].image) return;
	const int f = a->currentFrame();
	if (f == sprites[n].shown_frame) return;
	sprites[n].shown_frame = f;
	// a shallow copy: the frame's pixels are shared, not duplicated
	*sprites[n].image = a->frame(f);
	if (sprites[n].transformed_image) makeTransformed(n);
	sprites[n].changed = true;
}

void SpriteLayer::refreshAnimating() {
	bool any = false;
	for (int n = 0; n < nsprites && !any; n++) {
		if (sprites[n].anim && sprites[n].visible && sprites[n].anim->isAnimating()) any = true;
	}
	anyAnimating = any;
}

bool SpriteLayer::collide(int n1, int n2, bool deep) {
	QPolygon p1, p2, result;
	QPoint center;
	QRect rect;
	if (n1==n2) return true;											// cant collide with itself
	if (!sprites[n1].visible || !sprites[n2].visible) return false; 	// cant collide if invisible
	if(!sprites[n1].position.intersects(sprites[n2].position))
		return false;

	if(sprites[n1].r==0 && sprites[n2].r==0){
		if(!deep) return true;
		rect=sprites[n1].position.intersected(sprites[n2].position);
	}else{
		if(sprites[n1].r==0){
			p1=QPolygon(sprites[n1].position);
		}else{
			p1 = QTransform().translate(0,0).rotateRadians(sprites[n1].r).scale(sprites[n1].s,sprites[n1].s).mapToPolygon(QRect(0, 0, sprites[n1].image->width(), sprites[n1].image->height()));
			center = p1.boundingRect().center();
			p1.translate(sprites[n1].x-center.x(), sprites[n1].y-center.y());
		}
		if(sprites[n2].r==0){
			p2=QPolygon(sprites[n2].position);
		}else{
			p2 = QTransform().translate(0,0).rotateRadians(sprites[n2].r).scale(sprites[n2].s,sprites[n2].s).mapToPolygon(QRect(0, 0, sprites[n2].image->width(), sprites[n2].image->height()));
			center = p2.boundingRect().center();
			p2.translate(sprites[n2].x-center.x(), sprites[n2].y-center.y());
		}

		result=p1.intersected(p2);
		if(result.isEmpty()) return false;
		if(!deep) return true;
		//this line can look stupid, but if we use only rect = result.boundingRect(), then we got from time to time
		//bome black lines on the edge of intersected rectangle after we print the two images
		//draw contact zone
		//rect = result.boundingRect();
		rect = result.boundingRect().intersected(sprites[n1].position).intersected(sprites[n2].position);
	}
	if(rect.isEmpty()) return false;

	// Debug
	//	QPainter *ian2;
	//	ian2 = new QPainter(graphics->image);
	//	ian2->drawPolygon(p1);
	//	ian2->drawPolygon(p2);
	//	ian2->drawPolygon(result);
	//	ian2->drawRect(result.boundingRect());
	//	ian2->end();
	//	delete ian2;
	//////////////////////////////////


	QImage *scan = new QImage(rect.size(), QImage::Format_ARGB32_Premultiplied);
	scan->fill(Qt::transparent);
	QPainter *sprite_painter = new QPainter(scan);
	if(sprites[n1].r==0 && sprites[n1].s==1){
		sprite_painter->drawImage(sprites[n1].position.x()-rect.x(),sprites[n1].position.y()-rect.y(), *sprites[n1].image);
	}else{
		sprite_painter->drawImage(sprites[n1].position.x()-rect.x(),sprites[n1].position.y()-rect.y(), *sprites[n1].transformed_image);
	}
	sprite_painter->setCompositionMode(QPainter::CompositionMode_DestinationIn);
	if(sprites[n2].r==0 && sprites[n2].s==1){
		sprite_painter->drawImage(sprites[n2].position.x()-rect.x(),sprites[n2].position.y()-rect.y(), *sprites[n2].image);
	}else{
		sprite_painter->drawImage(sprites[n2].position.x()-rect.x(),sprites[n2].position.y()-rect.y(), *sprites[n2].transformed_image);
	}
	sprite_painter->end();
	delete sprite_painter;

	//check collision comparing only alpha channel
	//(by pixel, not by byte: where the alpha byte is depends on the machine's byte order)
	bool flag=false;
	for(int y=0;y<scan->height() && !flag;y++){
		const QRgb* line = reinterpret_cast<const QRgb*>(scan->constScanLine(y));
		for(int x=0;x<scan->width();x++){
			if(qAlpha(line[x])){
				flag=true;
				break;
			}
		}
	}

	//debug - print collision zone
	//	painter->drawImage(0,0,*scan);
	//	painter->end();

	delete scan;
	return flag;
}

void SpriteLayer::forceRedrawAll(){
	for(int n=0;n<nsprites;n++){
		sprites[n].was_printed=false;
	}
}

void SpriteLayer::updateScreen(){
	if(nsprites<=0){
		graphics->draw_sprites_flag = false;
		return;
	}

	if (anyAnimating) {
		// bring every animation to the frame its clock says; one that has
		// run out of loops leaves the screen still from now on
		for (int n = 0; n < nsprites; n++) {
			if (sprites[n].anim) showCurrentFrame(n);
		}
		refreshAnimating();
	}

	QPainter *sprite_painter;
	QRegion region = QRegion(0,0,0,0);
	sprite_painter = new QPainter(graphics->spritesimage);
	bool flag=false;

	for(int n=0;n<nsprites;n++){
		if(sprites[n].was_printed){
			if(!sprites[n].visible){
				//clear old position if sprite is hidden now
				region+=sprites[n].last_position;
				sprites[n].was_printed=false;
			}else{
				if(sprites[n].changed){
					//prepare area for a moved sprite
					region+=sprites[n].last_position;
					region+=sprites[n].position;
				}
			}
		}else{
			//sprite become visible - clear area
			if(sprites[n].visible){
				region+=sprites[n].position; //Delete new - mark for first draw
			}
		}
	}

	graphics->sprites_clip_region = region;
	sprite_painter->setClipRegion(region);
	sprite_painter->setCompositionMode(QPainter::CompositionMode_Clear);
	sprite_painter->fillRect(region.boundingRect(),Qt::transparent);
	sprite_painter->setCompositionMode(QPainter::CompositionMode_SourceOver);
	double lasto=1.0;
	for(int n=0;n<nsprites;n++){
		if(sprites[n].visible){
				if(lasto!=sprites[n].o){
					lasto=sprites[n].o;
					sprite_painter->setOpacity(lasto);
				}
				if(sprites[n].s==1 && sprites[n].r==0){
					if(sprites[n].image){
						if(graphics->sprites_clip_region.intersects(sprites[n].position)){
							sprite_painter->drawImage(sprites[n].position, *sprites[n].image);
							sprites[n].last_position=sprites[n].position;
							sprites[n].was_printed=true;
							sprites[n].changed=false;
						}
						graphics->sprites_clip_region+=sprites[n].position;
						flag = true;
					}
				}else{
					if(sprites[n].transformed_image){
						if(graphics->sprites_clip_region.intersects(sprites[n].position)){
							sprite_painter->drawImage(sprites[n].position, *sprites[n].transformed_image);
							sprites[n].last_position=sprites[n].position;
							sprites[n].was_printed=true;
							sprites[n].changed=false;
						}
						graphics->sprites_clip_region+=sprites[n].position;
						flag = true;
					}
				}

		}
	}
	sprite_painter->end();
	delete sprite_painter;
	graphics->draw_sprites_flag = flag;

}

/* xzgv 0.7 - picture viewer for X, with file selector.
 * Copyright (C) 1999,2000 Russell Marks. See main.c for license details.
 *
 * backend.c - picture rendering and (to a certain extent) loading.
 *
 * This is intended to be a reasonably generic wrapper for the library
 * which is actually doing the work, to ease any transition to
 * something else. It used to wrap Imlib 1.x, but that needs GTK+ 1.x;
 * the GTK+ 2.x version uses gdk-pixbuf.
 *
 * The basic assumptions are:
 *
 * - all pictures loaded as 24-bit, with no alpha and no padding between
 *   rows. The rest of xzgv relies on this when using image->rgb, so
 *   anything we get from gdk-pixbuf (which pads rows, and may have alpha)
 *   has to go through packed_from_pixbuf().
 *
 * - a 24-bit copy is stored in an opaque (or mostly opaque) image
 *   structure of some sort; this is then rendered as needed.
 *
 * - there can be at least one pixmap `associated' with the image;
 *   that is, you can say `render', and it does that saving the pixmap
 *   details somewhere, so you can just say `draw' later. This could
 *   be emulated via xzgv_image's `backend_ext' pointer if need be.
 *
 * - it's possible to get a closest-match colour.
 *
 * - XXX probably others :-)
 */

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <string.h>
#include <unistd.h>
#include <gtk/gtk.h>

#include "backend.h"
#include "main.h"
#include "misc.h"
#include "readpng.h"


/* backend's private image data (xzgv_image's `backend_image') */
struct backend_data
  {
  GdkPixbuf *pixbuf;		/* always packed 24-bit RGB */
  GdkPixmap *pixmap;		/* pixmap `associated' with image, or NULL */
  int have_map;			/* true if map[] should be applied */
  unsigned char map[256];	/* value mapping to apply when rendering */
  };

#define BACKEND_DATA(x)		((struct backend_data *)((x)->backend_image))

/* max. width/height, limited by X */
#define MAX_DIMENSION		32767

static GdkRgbDither dither_type=GDK_RGB_DITHER_NORMAL;



/* do any initialisation the backend needs. Should include any
 * visual/colormap change required.
 * returns 1 if ok, else 0. (If 0, should output descriptive error msg.)
 */
int backend_init(void)
{
gtk_widget_set_default_colormap(gdk_rgb_get_colormap());

return(1);
}


/* init an image - the usual thing is to clear out the struct.
 * Note that stuff done here should be stuff which NEVER fails.
 */
void backend_image_init(xzgv_image *image)
{
image->rgb=NULL;
image->w=0; image->h=0;
image->backend_image=NULL;
image->backend_ext=NULL;
}


/* convenience function to update `public' info in xzgv_image
 * from private info.
 */
static void public_info_update(xzgv_image *image)
{
GdkPixbuf *pixbuf=BACKEND_DATA(image)->pixbuf;

image->rgb=gdk_pixbuf_get_pixels(pixbuf);
image->w=gdk_pixbuf_get_width(pixbuf);
image->h=gdk_pixbuf_get_height(pixbuf);
}


/* used to free pixel data malloced by us */
static void free_pixels(guchar *pixels,gpointer data)
{
free(pixels);
}


/* allocate space for w x h packed RGB pixels. Returns NULL if we can't. */
static unsigned char *alloc_rgb(int w,int h)
{
if(w<=0 || h<=0) return(NULL);

return(malloc((size_t)w*h*3));
}


/* make a pixbuf from packed (malloced) RGB data, which it takes over. */
static GdkPixbuf *pixbuf_from_rgb(unsigned char *rgb,int w,int h)
{
return(gdk_pixbuf_new_from_data(rgb,GDK_COLORSPACE_RGB,FALSE,8,
                                w,h,w*3,free_pixels,NULL));
}


/* make malloced packed RGB data from any 8-bit RGB/RGBA pixbuf.
 * Anything transparent is blended onto black, like in readpng.c.
 */
static unsigned char *packed_from_pixbuf(GdkPixbuf *pixbuf)
{
int w=gdk_pixbuf_get_width(pixbuf),h=gdk_pixbuf_get_height(pixbuf);
int stride=gdk_pixbuf_get_rowstride(pixbuf);
int channels=gdk_pixbuf_get_n_channels(pixbuf);
int alpha=gdk_pixbuf_get_has_alpha(pixbuf);
const unsigned char *pixels=gdk_pixbuf_get_pixels(pixbuf),*src;
unsigned char *rgb,*dst;
int x,y,i;

if((rgb=alloc_rgb(w,h))==NULL)
  return(NULL);

for(dst=rgb,y=0;y<h;y++)
  {
  src=pixels+(size_t)y*stride;
  if(!alpha && channels==3)
    {
    memcpy(dst,src,w*3);
    dst+=w*3;
    }
  else
    for(x=0;x<w;x++,src+=channels)
      for(i=0;i<3;i++)
        *dst++=alpha?(src[i]*src[3]+127)/255:src[i];
  }

return(rgb);
}


/* mark an image as `changed', i.e. `dirty' it. */
void backend_image_changed(xzgv_image *image)
{
/* nothing needed, as we don't cache anything */
}


/* flip image vertically. Should `dirty' image if needed.
 * Should also update xzgv_image's rgb/w/h fields (use public_info_update()).
 * This shouldn't require extra memory and so shouldn't fail, but if it
 * does, the func should give error and exit itself.
 */
void backend_flip_vert(xzgv_image *image)
{
int x,y,len=image->w*3;
unsigned char *ptr1,*ptr2,tmp;

for(y=0;y<image->h/2;y++)
  {
  ptr1=image->rgb+(size_t)y*len;
  ptr2=image->rgb+(size_t)(image->h-1-y)*len;
  for(x=0;x<len;x++)
    tmp=*ptr1,*ptr1++=*ptr2,*ptr2++=tmp;
  }
}


/* flip image horizontally, similarly. */
void backend_flip_horiz(xzgv_image *image)
{
int x,y,i;
unsigned char *ptr1,*ptr2,tmp;

for(y=0;y<image->h;y++)
  {
  ptr1=image->rgb+(size_t)y*image->w*3;
  ptr2=ptr1+(image->w-1)*3;
  for(x=0;x<image->w/2;x++,ptr1+=3,ptr2-=3)
    for(i=0;i<3;i++)
      tmp=ptr1[i],ptr1[i]=ptr2[i],ptr2[i]=tmp;
  }
}


/* do a rotate. This does need extra memory, so we give an error and exit
 * if we run out.
 */
static void rotate(xzgv_image *image,int clockwise)
{
struct backend_data *data=BACKEND_DATA(image);
int x,y,w=image->w,h=image->h;
unsigned char *rgb,*src,*dst;
ptrdiff_t step;

if((rgb=alloc_rgb(h,w))==NULL)
  quit_no_mem();

/* go through destination in order, working along the source's columns */
step=(ptrdiff_t)w*3;
if(clockwise) step=-step;

for(dst=rgb,y=0;y<w;y++)
  {
  if(clockwise)
    src=image->rgb+((size_t)(h-1)*w+y)*3;
  else
    src=image->rgb+(w-1-y)*3;
  for(x=0;x<h;x++,src+=step)
    {
    *dst++=src[0];
    *dst++=src[1];
    *dst++=src[2];
    }
  }

g_object_unref(data->pixbuf);
data->pixbuf=pixbuf_from_rgb(rgb,h,w);
public_info_update(image);
}


/* rotate image clockwise. */
void backend_rotate_cw(xzgv_image *image)
{
rotate(image,1);
}


/* rotate image anti-clockwise. */
void backend_rotate_acw(xzgv_image *image)
{
rotate(image,0);
}


/* create an image from RGB data, given width and height.
 * This version should do so *non-destructively*, by making a copy of
 * the data - the data passed to it should be left intact (and if it was
 * malloced, will need to later be freed by the caller).
 */
xzgv_image *backend_create_image_from_data(unsigned char *rgb,int w,int h)
{
unsigned char *rgbcopy;

/* no non-destructive version, so copy and use destructive one */
if((rgbcopy=alloc_rgb(w,h))==NULL)
  return(NULL);

memcpy(rgbcopy,rgb,(size_t)w*h*3);
return(backend_create_image_from_data_destructively(rgbcopy,w,h));
}


/* create an image from RGB data, *destructively*.
 * This takes over the rgb data passed to it, such that a) the caller
 * should NOT free it, and b) the data may change (e.g. if we do a flip).
 *
 * *On error, the rgb data must be freed.* This is, after all, meant
 * to be destructive, such that the caller need not care about the
 * rgb data after. It also means that the rgb data MUST have been
 * malloced... :-)
 */
xzgv_image *backend_create_image_from_data_destructively(unsigned char *rgb,
                                                         int w,int h)
{
struct backend_data *data;
xzgv_image *im;

if(w<=0 || h<=0 || (im=malloc(sizeof(xzgv_image)))==NULL)
  {
  free(rgb);
  return(NULL);
  }

if((data=malloc(sizeof(struct backend_data)))==NULL)
  {
  free(im);
  free(rgb);
  return(NULL);
  }

data->pixbuf=pixbuf_from_rgb(rgb,w,h);
data->pixmap=NULL;
data->have_map=0;

backend_image_init(im);
im->backend_image=data;
public_info_update(im);

return(im);
}


/* try to read a file by getting ImageMagick to convert it to PNG.
 * (Imlib 1.x used to do this for us.) Returns NULL if that didn't work.
 */
static xzgv_image *create_image_with_imagemagick(char *filename)
{
/* it's `magick' in version 7, `convert' before that */
static char *progs[]={"magick","convert",NULL};
char *argv[8];
char *tmpname,*src,*dst;
unsigned char *rgb;
xzgv_image *ret=NULL;
int f,fd,w,h,status;

if((fd=g_file_open_tmp("xzgvXXXXXX",&tmpname,NULL))==-1)
  return(NULL);
close(fd);

/* the `./' stops odd filenames looking like options or `format:' prefixes,
 * and [0] means just use the first picture in the file.
 */
src=g_strdup_printf("%s%s[0]",*filename=='/'?"":"./",filename);
dst=g_strdup_printf("png:%s",tmpname);

for(f=0;progs[f]!=NULL && ret==NULL;f++)
  {
  argv[0]=progs[f];
  argv[1]=src;
  argv[2]="-depth";
  argv[3]="8";
  argv[4]=dst;
  argv[5]=NULL;
  if(g_spawn_sync(NULL,argv,NULL,
                  G_SPAWN_SEARCH_PATH|G_SPAWN_STDOUT_TO_DEV_NULL|
                  G_SPAWN_STDERR_TO_DEV_NULL,
                  NULL,NULL,NULL,NULL,&status,NULL))
    {
    if(status==0 && read_png_file(tmpname,&rgb,&w,&h))
      {
      if(w<=MAX_DIMENSION && h<=MAX_DIMENSION)
        ret=backend_create_image_from_data_destructively(rgb,w,h);
      else
        free(rgb);
      }
    break;	/* it ran, so no point trying the other one */
    }
  }

unlink(tmpname);
g_free(tmpname);
g_free(src);
g_free(dst);

return(ret);
}


/* create an image from a given picture file.
 * The most important formats are dealt with by xzgv directly; this gets
 * whatever's left.
 *
 * This must return NULL (freeing image if necessary) if the picture
 * is larger than 32767 pixels in either dimension.
 */
xzgv_image *backend_create_image_from_file(char *filename)
{
GdkPixbuf *pixbuf;
unsigned char *rgb;
int w,h;

if((pixbuf=gdk_pixbuf_new_from_file(filename,NULL))==NULL)
  return(create_image_with_imagemagick(filename));

w=gdk_pixbuf_get_width(pixbuf);
h=gdk_pixbuf_get_height(pixbuf);

rgb=NULL;
if(w<=MAX_DIMENSION && h<=MAX_DIMENSION)
  rgb=packed_from_pixbuf(pixbuf);

g_object_unref(pixbuf);

if(rgb==NULL)
  return(NULL);

return(backend_create_image_from_data_destructively(rgb,w,h));
}


/* return a new ref to a pixbuf of the image, at the given size and with any
 * value mapping applied. Returns NULL if we ran out of memory.
 */
static GdkPixbuf *make_render_pixbuf(xzgv_image *image,int w,int h)
{
struct backend_data *data=BACKEND_DATA(image);
GdkPixbuf *pixbuf;
unsigned char *ptr;
int x,y,stride;

if(w==image->w && h==image->h)
  {
  if(!data->have_map)
    return(g_object_ref(data->pixbuf));
  pixbuf=gdk_pixbuf_copy(data->pixbuf);
  }
else
  pixbuf=gdk_pixbuf_scale_simple(data->pixbuf,w,h,GDK_INTERP_NEAREST);

if(pixbuf==NULL)
  return(NULL);

if(data->have_map)
  {
  stride=gdk_pixbuf_get_rowstride(pixbuf);
  for(y=0;y<h;y++)
    {
    ptr=gdk_pixbuf_get_pixels(pixbuf)+(size_t)y*stride;
    for(x=0;x<w*3;x++,ptr++)
      *ptr=data->map[*ptr];
    }
  }

return(pixbuf);
}


/* render image at (x,y) in window (at actual size).
 * It should not leave any random pixmaps lying around. :-)
 */
void backend_render_image_into_window(xzgv_image *image,GdkWindow *win,
                                      int x,int y)
{
GdkPixbuf *pixbuf=make_render_pixbuf(image,image->w,image->h);

if(pixbuf==NULL) return;

gdk_draw_pixbuf(win,mainwin->style->black_gc,pixbuf,
                0,0,x,y,image->w,image->h,dither_type,x,y);
g_object_unref(pixbuf);
}


/* render a pixmap from the image (at the given size), which is then
 * associated with it.
 *
 * returns 1 if ok, else 0.
 */
int backend_render_pixmap_for_image(xzgv_image *image,int x,int y)
{
struct backend_data *data=BACKEND_DATA(image);
GdkPixbuf *pixbuf;
GdkPixmap *pixmap;

if((pixbuf=make_render_pixbuf(image,x,y))==NULL)
  return(0);

/* a depth of -1 makes it match the main window */
pixmap=gdk_pixmap_new(mainwin->window,x,y,-1);
if(pixmap)
  {
  gdk_draw_pixbuf(pixmap,mainwin->style->black_gc,pixbuf,
                  0,0,0,0,x,y,dither_type,0,0);

  if(data->pixmap)		/* not normally the case */
    backend_pixmap_destroy(data->pixmap);
  data->pixmap=pixmap;
  }

g_object_unref(pixbuf);

return(pixmap!=NULL);
}


/* return the most recently rendered pixmap associated with the image,
 * de-associating it from the image. The returned pixmap should not be
 * modified. Returns NULL if there was no associated pixmap.
 */
GdkPixmap *backend_get_and_detach_pixmap(xzgv_image *image)
{
GdkPixmap *ret=BACKEND_DATA(image)->pixmap;

BACKEND_DATA(image)->pixmap=NULL;
return(ret);
}


/* free a pixmap generated by the backend. */
void backend_pixmap_destroy(GdkPixmap *pixmap)
{
g_object_unref(pixmap);
}


/* destroy image. */
void backend_image_destroy(xzgv_image *image)
{
struct backend_data *data=BACKEND_DATA(image);

if(data)
  {
  if(data->pixmap)
    backend_pixmap_destroy(data->pixmap);
  g_object_unref(data->pixbuf);
  free(data);
  }

free(image);
}


/* get high-colour (15/16-bit) dithering status.
 * returns 1 if enabled, 0 if disabled, else -1 which indicates that
 * the current visual does not support hicol dithering.
 */
int backend_get_hicol_dither(void)
{
int depth=gdk_visual_get_system()->depth;

if(depth!=15 && depth!=16)
  return(-1);

return(dither_type==GDK_RGB_DITHER_MAX);
}


/* set high-colour dithering status.
 * Should not be called if backend_get_hicol_dither() returned -1.
 */
void backend_set_hicol_dither(int on)
{
/* `normal' only dithers in 8-bit or less, `max' does it in 15/16-bit too */
dither_type=on?GDK_RGB_DITHER_MAX:GDK_RGB_DITHER_NORMAL;
}


/* get colour which most closely matches arg's RGB fields
 * (sets col->pixel).
 */
void backend_get_closest_colour(GdkColor *col)
{
gdk_rgb_find_color(gdk_rgb_get_colormap(),col);
}


/* set value mapping to apply to all three colour channels when
 * rendering. This doesn't change image->rgb.
 */
void backend_set_value_mapping(xzgv_image *image,unsigned char *map)
{
struct backend_data *data=BACKEND_DATA(image);
int f;

memcpy(data->map,map,sizeof(data->map));

/* don't bother applying it if it makes no difference */
data->have_map=0;
for(f=0;f<256;f++)
  if(map[f]!=f)
    data->have_map=1;
}


/* a fairly high-level one, which is unfortunately required:
 *
 * read XPM data from string array and render into pixmap, also returning
 * a bitmap mask matching any transparent parts. The main window must exist.
 *
 * returns 1 if ok, else 0.
 */
int backend_create_pixmap_from_xpm_data(const char **data,
                                        GdkPixmap **pixmap,GdkBitmap **mask)
{
/* GDK has its own XPM reader; gdk-pixbuf's one is optional these days */
*mask=NULL;
*pixmap=gdk_pixmap_create_from_xpm_d(mainwin->window,mask,NULL,(gchar **)data);

return(*pixmap!=NULL);
}

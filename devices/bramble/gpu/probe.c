#include <string.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <stdio.h>
int main(){
 EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
 if(!eglInitialize(d,NULL,NULL)){printf("egl init %x\n",eglGetError());return 1;}
 EGLint a[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,EGL_NONE},n;
 EGLConfig c;if(!eglChooseConfig(d,a,&c,1,&n)||!n)return 4;
 EGLContext ctx=eglCreateContext(d,c,EGL_NO_CONTEXT,(EGLint[]){EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE});
 EGLSurface s=eglCreatePbufferSurface(d,c,(EGLint[]){EGL_WIDTH,64,EGL_HEIGHT,64,EGL_NONE});
 if(!eglMakeCurrent(d,s,s,ctx)){printf("current %x\n",eglGetError());return 2;}
 const char *renderer=(const char *)glGetString(GL_RENDERER); if(!renderer || !strstr(renderer,"Turnip"))return 3;
 printf("%s %s\n",glGetString(GL_RENDERER),glGetString(GL_VERSION));fflush(stdout);
 glClearColor(1,0,0,1);glClear(GL_COLOR_BUFFER_BIT);unsigned p=0;glReadPixels(0,0,1,1,GL_RGBA,GL_UNSIGNED_BYTE,&p);printf("%x\n",p);return p!=0xff0000ff;
}

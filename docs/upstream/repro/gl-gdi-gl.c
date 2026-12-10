/* Research reproducer for upstream report draft #13 (not for upstream inclusion).
 *
 * One window: (1) OpenGL clears red and swaps, (2) GDI fills green,
 * (3) a new OpenGL context is created, clears blue and swaps once.
 * Each stage holds for STAGE_MS so the window can be captured from the host.
 * Expected sequence: red, green, blue.
 *
 * Build: x86_64-w64-mingw32-gcc -O1 -o gl-gdi-gl.exe gl-gdi-gl.c -lopengl32 -lgdi32 -luser32
 */
#include <windows.h>
#include <GL/gl.h>
#include <stdio.h>

#define STAGE_MS 4000

static void pump(DWORD ms)
{
    DWORD end = GetTickCount() + ms;
    MSG msg;
    while ((LONG)(end - GetTickCount()) > 0)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(10);
    }
}

static HGLRC gl_fill(HDC dc, float r, float g, float b)
{
    HGLRC ctx = wglCreateContext(dc);
    wglMakeCurrent(dc, ctx);
    glClearColor(r, g, b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    SwapBuffers(dc);
    return ctx;
}

int main(void)
{
    PIXELFORMATDESCRIPTOR pfd = {sizeof(pfd), 1, PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER,
                                 PFD_TYPE_RGBA, 32};
    HWND hwnd = CreateWindowExW(0, L"static", L"gl-gdi-gl", WS_POPUP | WS_VISIBLE, 100, 100, 300, 300,
                                NULL, NULL, NULL, NULL);
    HDC dc = GetDC(hwnd);
    HGLRC ctx;
    RECT rc = {0, 0, 300, 300};
    HBRUSH green = CreateSolidBrush(RGB(0, 255, 0));

    SetPixelFormat(dc, ChoosePixelFormat(dc, &pfd), &pfd);
    pump(500);

    printf("STAGE red (GL)\n"); fflush(stdout);
    ctx = gl_fill(dc, 1, 0, 0);
    pump(STAGE_MS);

    printf("STAGE green (GDI)\n"); fflush(stdout);
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(ctx);
    FillRect(dc, &rc, green);
    GdiFlush();
    pump(STAGE_MS);

    printf("STAGE blue (new GL context, one swap)\n"); fflush(stdout);
    ctx = gl_fill(dc, 0, 0, 1);
    pump(STAGE_MS);

    printf("STAGE done\n"); fflush(stdout);
    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(ctx);
    return 0;
}

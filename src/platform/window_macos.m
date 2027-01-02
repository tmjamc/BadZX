#include "window_macos.h"

#define GL_SILENCE_DEPRECATION
#define GLFW_EXPOSE_NATIVE_COCOA
#define GLFW_EXPOSE_NATIVE_NSGL
#include <GLFW/glfw3native.h>
#import <Cocoa/Cocoa.h>
#import <OpenGL/OpenGL.h>
#import <objc/runtime.h>

// The full screen of the system puts the window in a desktop of its own without BadZX knowing it: its size would be saved as the normal one

@interface BadZXFullScreenItem : NSObject
@property void (*action)(void);
@end

@implementation BadZXFullScreenItem
- (void)toggle:(id)sender
{
    (void)sender;
    self.action();
}
@end

// Without fields of its own, so the context that GLFW created can change to this class
@interface BadZXContext : NSOpenGLContext
@end

@implementation BadZXContext
- (void)update
{
    CGLLockContext([self CGLContextObj]);
    [super update];
    CGLUnlockContext([self CGLContextObj]);
}
@end

static void (*open_file_action)(const char* path);

// Only the first one
static void open_files(id self, SEL command, NSApplication* application, NSArray<NSString*>* files)
{
    (void)self;
    (void)command;

    if ([files count] > 0)
    {
        open_file_action([[files objectAtIndex:0] UTF8String]);
    }
    [application replyToOpenOrPrint:NSApplicationDelegateReplySuccess];
}

void Window_macos_set_open_file_action(void (*action)(const char* path))
{
    @autoreleasepool
    {
        open_file_action = action;

        // GLFW has no callback for it, and its delegate receives the file before glfwInit returns
        class_addMethod(objc_getClass("GLFWApplicationDelegate"), @selector(application:openFiles:), (IMP)open_files, "v@:@@");

        // It would also send the files of the command line, which App_main opens as in the other systems
        [[NSUserDefaults standardUserDefaults] registerDefaults:@{ @"NSTreatUnknownArgumentsAsOpen": @"NO" }];
    }
}

void Window_macos_set_full_screen_action(void (*action)(void))
{
    @autoreleasepool
    {
        BadZXFullScreenItem* target = [[BadZXFullScreenItem alloc] init]; // The menu doesn't own it: it's kept until the end
        target.action = action;

        for (NSMenuItem* menu in [[NSApp mainMenu] itemArray])
        {
            for (NSMenuItem* item in [[menu submenu] itemArray])
            {
                if ([item action] == @selector(toggleFullScreen:))
                {
                    [item setTitle:@"Full Screen"];
                    [item setTarget:target];
                    [item setAction:@selector(toggle:)];
                }
            }
        }
    }
}

void Window_macos_disable_full_screen_button(GLFWwindow* window)
{
    @autoreleasepool
    {
        [(NSWindow*)glfwGetCocoaWindow(window) setCollectionBehavior:NSWindowCollectionBehaviorFullScreenNone | NSWindowCollectionBehaviorManaged];
    }
}

static void set_full_screen_level(GLFWwindow* window, NSWindowLevel level)
{
    if (glfwGetWindowMonitor(window) != NULL)
    {
        [(NSWindow*)glfwGetCocoaWindow(window) setLevel:level];
    }
}

void Window_macos_share_full_screen(GLFWwindow* window)
{
    @autoreleasepool
    {
        // Of the program, not of the window: it stays on top while the window of the detached UI has the focus
        NSNotificationCenter* center = [NSNotificationCenter defaultCenter];
        [center addObserverForName:NSApplicationDidResignActiveNotification object:nil queue:nil usingBlock:^(NSNotification* notification)
        {
            (void)notification;
            set_full_screen_level(window, NSNormalWindowLevel);
        }];
        [center addObserverForName:NSApplicationDidBecomeActiveNotification object:nil queue:nil usingBlock:^(NSNotification* notification)
        {
            (void)notification;
            set_full_screen_level(window, NSMainMenuWindowLevel + 1); // The one that GLFW gives it
        }];
    }
}

void Window_macos_update_pointer(GLFWwindow* window)
{
    @autoreleasepool
    {
        // What the view of GLFW does when the system asks for the pointer. It doesn't use the event, and it keeps the count of GLFW right
        [[(NSWindow*)glfwGetCocoaWindow(window) contentView] cursorUpdate:[NSApp currentEvent]];
    }
}

void Window_macos_protect_context(GLFWwindow* window)
{
    object_setClass(glfwGetNSGLContext(window), [BadZXContext class]);
}

void Window_macos_lock_context(GLFWwindow* window)
{
    CGLLockContext([(NSOpenGLContext*)glfwGetNSGLContext(window) CGLContextObj]);
}

void Window_macos_unlock_context(GLFWwindow* window)
{
    CGLUnlockContext([(NSOpenGLContext*)glfwGetNSGLContext(window) CGLContextObj]);
}

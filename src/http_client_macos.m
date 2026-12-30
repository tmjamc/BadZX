#include "http_client.h"

#include <stdlib.h>
#include <string.h>
#import <Foundation/Foundation.h>

#define STEP_TIMEOUT  5.0 // Seconds without receiving anything
#define TOTAL_TIMEOUT 20.0

// Compiled without ARC, as window_macos.m

@interface BadZXDownload : NSObject <NSURLSessionDataDelegate>
@property (retain) NSMutableData* data;
@property (assign) NSUInteger maxLength;
@property (assign) dispatch_semaphore_t finished;
@property (assign) int status;
@end

@implementation BadZXDownload
- (void)URLSession:(NSURLSession*)session dataTask:(NSURLSessionDataTask*)task didReceiveData:(NSData*)data
{
    (void)session;
    if (data.length > self.maxLength - self.data.length)
    {
        [task cancel]; // It ends with an error
        return;
    }
    [self.data appendData:data];
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task willPerformHTTPRedirection:(NSHTTPURLResponse*)response newRequest:(NSURLRequest*)request completionHandler:(void (^)(NSURLRequest*))completionHandler
{
    (void)session;
    (void)response;
    const BOOL wasSecure = [task.originalRequest.URL.scheme.lowercaseString isEqualToString:@"https"];
    const BOOL isSecure = [request.URL.scheme.lowercaseString isEqualToString:@"https"];
    if (wasSecure && !isSecure)
    {
        [task cancel];
        completionHandler(nil);
        return;
    }
    completionHandler(request);
}

- (void)URLSession:(NSURLSession*)session task:(NSURLSessionTask*)task didCompleteWithError:(NSError*)error
{
    (void)session;
    if (error == nil && [task.response isKindOfClass:[NSHTTPURLResponse class]])
    {
        self.status = (int)((NSHTTPURLResponse*)task.response).statusCode;
    }
    dispatch_semaphore_signal(self.finished);
}
@end

static NSURLSession* session;
static BadZXDownload* download;

bool Http_client_init(const char* user_agent)
{
    @autoreleasepool
    {
        NSURLSessionConfiguration* configuration = [NSURLSessionConfiguration ephemeralSessionConfiguration];
        configuration.timeoutIntervalForRequest = STEP_TIMEOUT;
        configuration.timeoutIntervalForResource = TOTAL_TIMEOUT;
        configuration.HTTPCookieStorage = nil;
        configuration.URLCache = nil;
        configuration.HTTPAdditionalHeaders = @{ @"User-Agent" : [NSString stringWithUTF8String:user_agent] };

        // The same one for all the requests, which keeps the connection open for the next one. Its messages arrive on a thread of the system
        download = [[BadZXDownload alloc] init];
        session = [[NSURLSession sessionWithConfiguration:configuration delegate:download delegateQueue:nil] retain];
        return session != nil;
    }
}

void Http_client_clean_up(void)
{
    @autoreleasepool
    {
        [session invalidateAndCancel];
        [session release];
        [download release];
        session = nil;
        download = nil;
    }
}

int Http_client_get(const char* url, size_t max_length, uint8_t** buffer, size_t* length)
{
    *buffer = NULL;
    *length = 0;

    @autoreleasepool
    {
        NSURL* address = [NSURL URLWithString:[NSString stringWithUTF8String:url]];
        if (session == nil || address == nil)
        {
            return 0;
        }

        download.data = [NSMutableData data];
        download.maxLength = max_length;
        download.status = 0;
        download.finished = dispatch_semaphore_create(0);

        // It always ends, at the latest with the timeout
        [[session dataTaskWithURL:address] resume];
        dispatch_semaphore_wait(download.finished, DISPATCH_TIME_FOREVER);
        dispatch_release(download.finished);

        int status = download.status;
        const NSUInteger data_length = download.data.length;
        if (status != 0 && data_length > 0)
        {
            *buffer = malloc(data_length);
            if (*buffer != NULL)
            {
                memcpy(*buffer, download.data.bytes, data_length);
                *length = data_length;
            }
            else
            {
                status = 0;
            }
        }

        download.data = nil;
        return status;
    }
}

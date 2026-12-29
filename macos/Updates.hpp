#pragma once
#include "Cocoa.hpp"
#ifndef ORBIT_CROSS_MAC
namespace orbit {
inline Release parseRelease(NSData* data) {
    if (!data || !data.length || data.length>1024*1024) throw std::runtime_error(badResponse);
    id document=[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
    if (![document isKindOfClass:NSDictionary.class]) throw std::runtime_error(badResponse);
    NSDictionary* object=document;
    auto field=[](id value) -> Text {
        if (![value isKindOfClass:NSString.class]) throw std::runtime_error(badResponse);
        NSString* str=value;
        return Text(str.UTF8String,[str lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    };
    if (object[@"draft"]!=(__bridge id)kCFBooleanFalse || object[@"prerelease"]!=(__bridge id)kCFBooleanFalse ||
        ![object[@"assets"] isKindOfClass:NSArray.class]) throw std::runtime_error(badResponse);
    auto result=Release::fromTag(field(object[@"tag_name"]));
    for (NSDictionary* asset in object[@"assets"]) {
        if (![asset isKindOfClass:NSDictionary.class]) throw std::runtime_error(badResponse);
        result.asset(field(asset[@"name"]),field(asset[@"state"]),field(asset[@"browser_download_url"]));
    }
    return result;
}

// Called only by the explicit version button, on its own worker. No persistent
// cookies, credentials, cache, analytics or paths from the current scan.
inline Release latestRelease() {
    @autoreleasepool {
        NSURL* url=[NSURL URLWithString:string("https://api.github.com"+Text(latestPath))];
        auto config=NSURLSessionConfiguration.ephemeralSessionConfiguration;
        config.HTTPCookieStorage=nil;
        config.URLCredentialStorage=nil;
        config.URLCache=nil;
        config.timeoutIntervalForRequest=8;
        config.timeoutIntervalForResource=15;
        auto session=[NSURLSession sessionWithConfiguration:config];
        auto request=[NSMutableURLRequest requestWithURL:url];
        [request setValue:@"application/vnd.github+json" forHTTPHeaderField:@"Accept"];
        [request setValue:@"OrbitDisk" forHTTPHeaderField:@"User-Agent"];
        auto done=dispatch_semaphore_create(0);
        __block NSData* bytes=nil;
        __block int status=0;
        auto task=[session dataTaskWithRequest:request completionHandler:
            ^(NSData* body,NSURLResponse* response,NSError* error) {
                if (!error && [response isKindOfClass:NSHTTPURLResponse.class] && [url isEqual:response.URL]) {
                    status=int(((NSHTTPURLResponse*)response).statusCode);
                    bytes=body;
                }
                dispatch_semaphore_signal(done);
            }];
        [task resume];
        [session finishTasksAndInvalidate];
        if (dispatch_semaphore_wait(done,dispatch_time(DISPATCH_TIME_NOW,17*NSEC_PER_SEC))) {
            [task cancel];
            throw std::runtime_error(offline);
        }
        checkStatus(status);
        return parseRelease(bytes);
    }
}
} // namespace orbit
#endif

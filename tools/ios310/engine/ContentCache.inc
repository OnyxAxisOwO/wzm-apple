// Offline copies of the three public, immutable startup catalog descriptors
// observed by this lab. Never substitute account responses or redirect other
// traffic. The game continues to own its real content downloads.
#import "LocalCatalog.h"
static NSDictionary<NSString *, NSData *> *LocalPublicAssets(void) {
    static NSDictionary<NSString *, NSData *> *assets;
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        assets=@{
           @"https://prod.cdni.callofduty.com/wzm/ff/19854920/ios/hwc_override.ff":
              [NSData dataWithBytesNoCopy:(void *)lpHardware length:sizeof(lpHardware) freeWhenDone:NO],
           @"https://prod.cdni.callofduty.com/wzm/shard_cdn/ios/_manifest/cdni.meta":
              [NSData dataWithBytesNoCopy:(void *)lpMeta length:sizeof(lpMeta) freeWhenDone:NO],
           @"https://prod.cdni.callofduty.com/wzm/shard_cdn/ios/_manifest/environment.config":
              [NSData dataWithBytesNoCopy:(void *)lpEnvironment length:sizeof(lpEnvironment) freeWhenDone:NO]
        };
    });
    return assets;
}
static NSData *LocalPublicData(NSURLRequest *request) {
    if ((![request.HTTPMethod isEqualToString:@"GET"] && ![request.HTTPMethod isEqualToString:@"HEAD"]) || request.HTTPBody || request.HTTPBodyStream ||
        [request valueForHTTPHeaderField:@"Authorization"] || [request valueForHTTPHeaderField:@"Range"]) return nil;
    return LocalPublicAssets()[request.URL.absoluteString];
}
static NSHTTPURLResponse *CatalogResponse(NSURL *url,NSData *data) {
    NSInteger status = 200;
    return [[NSHTTPURLResponse alloc] initWithURL:url statusCode:status HTTPVersion:@"HTTP/1.1"
        headerFields:@{@"Content-Type": [url.pathExtension isEqualToString:@"ff"] ? @"application/octet-stream" : @"application/json", @"Content-Length": @(data.length).stringValue,
                       @"Cache-Control":@"public, max-age=3600"}];
}
@interface LocalCatalog : NSURLProtocol
@end
@implementation LocalCatalog
+ (BOOL)canInitWithRequest:(NSURLRequest *)request {
    return LocalPublicData(request)!=nil;
}
+ (NSURLRequest *)canonicalRequestForRequest:(NSURLRequest *)request {return request;}
- (void)startLoading {
    NSData *data=LocalPublicData(self.request);
    if (!data) {
        [self.client URLProtocol:self didFailWithError:[NSError errorWithDomain:NSURLErrorDomain code:NSURLErrorResourceUnavailable userInfo:nil]];
        return;
    }
    report("local catalog %s",self.request.URL.lastPathComponent.UTF8String);
    [self.client URLProtocol:self didReceiveResponse:CatalogResponse(self.request.URL,data) cacheStoragePolicy:NSURLCacheStorageNotAllowed];
    if (data.length && ![self.request.HTTPMethod isEqualToString:@"HEAD"]) [self.client URLProtocol:self didLoadData:data];
    [self.client URLProtocolDidFinishLoading:self];
}
- (void)stopLoading {}
@end
static void installLocalCatalog(void) {
    [NSURLProtocol registerClass:LocalCatalog.class];
    [LocalPublicAssets() enumerateKeysAndObjectsUsingBlock:^(NSString *key,NSData *bytes,BOOL *stop) {
        NSURL *url=[NSURL URLWithString:key];
        NSCachedURLResponse *reply=[[NSCachedURLResponse alloc] initWithResponse:CatalogResponse(url,bytes)
            data:bytes userInfo:nil storagePolicy:NSURLCacheStorageAllowedInMemoryOnly];
        [NSURLCache.sharedURLCache storeCachedResponse:reply forRequest:[NSURLRequest requestWithURL:url]];
    }];
}


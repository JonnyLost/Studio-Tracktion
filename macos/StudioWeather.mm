// SPDX-License-Identifier: GPL-3.0-or-later
// Main-thread-owned cancellable native bridge. No callbacks into C++ or
// audio processing. Native completion handlers return a small JSON mailbox.
#import <Foundation/Foundation.h>
#import <CoreLocation/CoreLocation.h>
#include <cmath>
#include <dispatch/dispatch.h>
#include "../DailyPreludeWeatherModel.h"

@interface StudioWeatherService : NSObject <CLLocationManagerDelegate>
@property(nonatomic,strong) CLLocationManager* manager;
@property(nonatomic,strong) NSURLSession* session;
@property(nonatomic,strong) NSURLSessionDataTask* task;
@property(nonatomic,copy) NSString* result;
@property(nonatomic) NSUInteger generation;
@property(nonatomic) BOOL locating;
@property(nonatomic) BOOL requestedFix;
@property(nonatomic) BOOL permitPrompt;
- (void)cancel;
- (void)locate:(BOOL)allowPrompt;
- (void)forecastLat:(double)lat lon:(double)lon;
- (void)search:(NSString*)name;
@end

@implementation StudioWeatherService
- (void)publish:(NSDictionary*)value
{
    NSData* data = [NSJSONSerialization dataWithJSONObject:value options:0 error:nullptr];
    self.result = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]
                       : @"{\"error\":\"Weather response unavailable\"}";
}
- (void)fail:(NSString*)reason
{
    [self publish:@{@"error":reason}];
}
- (void)stopLocation
{
    self.locating = NO;
    self.requestedFix = NO;
    self.manager.delegate = nil;
    [self.manager stopUpdatingLocation];
    self.manager = nil;
}
- (void)cancel
{
    ++_generation;
    [self stopLocation];
    [self.task cancel];
    self.task = nil;
    [self.session invalidateAndCancel];
    self.session = nil;
    self.result = nil;
}
- (void)requestFix
{
    if (!self.locating || self.requestedFix || self.manager == nil) return;
    CLAuthorizationStatus auth = self.manager.authorizationStatus;
    if (auth == kCLAuthorizationStatusDenied || auth == kCLAuthorizationStatusRestricted)
    {
        [self stopLocation];
        [self fail:@"Location permission unavailable"];
    }
    else if (auth == kCLAuthorizationStatusNotDetermined)
    {
        if (!self.permitPrompt)
        {
            [self stopLocation];
            [self fail:@"Enable Current Location in Settings"];
        }
        // Prompt is sent once by locate:, not repeatedly by the delegate.
    }
    else
    {
        self.requestedFix = YES;
        [self.manager requestLocation];
    }
}
- (void)locate:(BOOL)allowPrompt
{
    [self cancel];
    self.permitPrompt = allowPrompt;
    self.locating = YES;
    self.manager = [[CLLocationManager alloc] init];
    self.manager.desiredAccuracy = kCLLocationAccuracyThreeKilometers;
    self.manager.delegate = self;
    if (self.manager.authorizationStatus == kCLAuthorizationStatusNotDetermined && allowPrompt)
        [self.manager requestWhenInUseAuthorization];
    [self requestFix];
}
- (void)locationManagerDidChangeAuthorization:(CLLocationManager*)manager
{
    if (manager == self.manager) [self requestFix];
}
- (void)locationManager:(CLLocationManager*)manager didUpdateLocations:(NSArray<CLLocation*>*)locations
{
    if (manager != self.manager || !self.locating) return;
    CLLocation* fix = locations.lastObject;
    if (fix == nil || fix.horizontalAccuracy < 0 || !CLLocationCoordinate2DIsValid(fix.coordinate)
        || fabs(fix.timestamp.timeIntervalSinceNow) > 600.0)
    {
        [self stopLocation];
        [self fail:@"Current location unavailable"];
        return;
    }
    // Never transmit the raw fix, and never persist current coordinates.
    const auto approximate = studio::weather::Coordinates { fix.coordinate.latitude, fix.coordinate.longitude }.approximate();
    [self stopLocation];
    [self forecastLat:approximate.latitude lon:approximate.longitude];
}
- (void)locationManager:(CLLocationManager*)manager didFailWithError:(NSError*)error
{
    if (manager != self.manager || !self.locating) return;
    [self stopLocation];
    [self fail:error.code == kCLErrorDenied ? @"Location permission unavailable" : @"Current location unavailable"];
}
- (void)fetch:(NSString*)endpoint query:(NSArray<NSURLQueryItem*>*)items kind:(NSString*)kind
{
    [self cancel];
    NSURLComponents* components = [NSURLComponents componentsWithString:endpoint];
    components.queryItems = items;
    NSURL* url = components.URL;
    if (!url) { [self fail:@"Invalid weather request"]; return; }
    NSURLSessionConfiguration* config = NSURLSessionConfiguration.ephemeralSessionConfiguration;
    config.timeoutIntervalForRequest = 12;
    config.timeoutIntervalForResource = 20;
    config.URLCache = nil;
    config.HTTPCookieStorage = nil;
    config.URLCredentialStorage = nil;
    config.HTTPShouldSetCookies = NO;
    self.session = [NSURLSession sessionWithConfiguration:config];
    const NSUInteger generation = self.generation;
    __weak StudioWeatherService* weakSelf = self;
    self.task = [self.session dataTaskWithURL:url completionHandler:^(NSData* data, NSURLResponse* response, NSError* error)
    {
        NSInteger status = [response isKindOfClass:NSHTTPURLResponse.class] ? ((NSHTTPURLResponse*)response).statusCode : 0;
        NSDictionary* payload = nil;
        if (error == nil && status == 200 && data.length > 0 && data.length <= 262144)
        {
            id parsed = [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
            if ([parsed isKindOfClass:NSDictionary.class]) payload = parsed;
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            StudioWeatherService* strong = weakSelf;
            if (strong == nil || strong.generation != generation) return;
            strong.task = nil;
            [strong.session finishTasksAndInvalidate];
            strong.session = nil;
            if (payload != nil)
                [strong publish:@{@"kind":kind, @"data":payload}];
            else
                [strong fail:@"Weather service unavailable"];
        });
    }];
    [self.task resume];
}
- (void)forecastLat:(double)lat lon:(double)lon
{
    const studio::weather::Coordinates raw { lat, lon };
    if (!raw.valid())
    { [self cancel]; [self fail:@"Invalid location"]; return; }
    // NSNumber.stringValue is locale-independent. Limit to a 0.1-degree grid.
    const auto coarse = raw.approximate();
    NSNumber* latitude = @(coarse.latitude);
    NSNumber* longitude = @(coarse.longitude);
    [self fetch:@"https://api.open-meteo.com/v1/forecast" query:@[
        [NSURLQueryItem queryItemWithName:@"latitude" value:latitude.stringValue],
        [NSURLQueryItem queryItemWithName:@"longitude" value:longitude.stringValue],
        [NSURLQueryItem queryItemWithName:@"current" value:@"temperature_2m,weather_code"],
        [NSURLQueryItem queryItemWithName:@"daily" value:@"temperature_2m_max,temperature_2m_min"],
        [NSURLQueryItem queryItemWithName:@"temperature_unit" value:@"celsius"],
        [NSURLQueryItem queryItemWithName:@"timezone" value:@"auto"],
        [NSURLQueryItem queryItemWithName:@"forecast_days" value:@"1"]
    ] kind:@"forecast"];
}
- (void)search:(NSString*)name
{
    [self fetch:@"https://geocoding-api.open-meteo.com/v1/search" query:@[
        [NSURLQueryItem queryItemWithName:@"name" value:name],
        [NSURLQueryItem queryItemWithName:@"count" value:@"8"],
        [NSURLQueryItem queryItemWithName:@"language" value:@"en"],
        [NSURLQueryItem queryItemWithName:@"format" value:@"json"]
    ] kind:@"cities"];
}
@end

extern "C" void* studioWeatherCreate()
{
    return (__bridge_retained void*)[[StudioWeatherService alloc] init];
}
extern "C" void studioWeatherDestroy(void* pointer)
{
    StudioWeatherService* service = (__bridge_transfer StudioWeatherService*)pointer;
    [service cancel];
}
extern "C" void studioWeatherCancel(void* pointer) { [(__bridge StudioWeatherService*)pointer cancel]; }
extern "C" void studioWeatherLocate(void* pointer, bool prompt) { [(__bridge StudioWeatherService*)pointer locate:prompt]; }
extern "C" void studioWeatherForecast(void* pointer, double lat, double lon)
{ [(__bridge StudioWeatherService*)pointer forecastLat:lat lon:lon]; }
extern "C" void studioWeatherSearch(void* pointer, const char* name)
{ [(__bridge StudioWeatherService*)pointer search:[NSString stringWithUTF8String:name]]; }
// Caller copies immediately on the main thread; result survives until the
// next explicit cancel or request. No ownership crosses the C ABI.
extern "C" const char* studioWeatherResult(void* pointer)
{ return [(__bridge StudioWeatherService*)pointer result].UTF8String; }

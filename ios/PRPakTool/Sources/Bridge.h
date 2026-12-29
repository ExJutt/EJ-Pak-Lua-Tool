#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

@interface PRPakBridge : NSObject
+ (NSString *)unpackPak:(NSString *)pakPath output:(NSString *)outDir;
+ (NSString *)repackPak:(NSString *)pakPath override:(NSString *)overrideDir output:(NSString *)outPak;
+ (NSString *)compileLua:(NSString *)srcPath out:(NSString *)outPath;
+ (NSString *)decompileLua:(NSString *)srcPath out:(NSString *)outPath;
+ (NSString *)versionString;
@end

NS_ASSUME_NONNULL_END

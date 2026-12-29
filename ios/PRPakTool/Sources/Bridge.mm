#import "Bridge.h"
#import <UIKit/UIKit.h>

@implementation PRPakBridge

+ (NSString *)versionString {
    return @"EJ Pak+Lua Tool v1.20 — Ex_Jutt";
}

+ (NSString *)unpackPak:(NSString *)pakPath output:(NSString *)outDir {
    return [NSString stringWithFormat:@"[stub] unpack %@ -> %@", pakPath.lastPathComponent, outDir.lastPathComponent];
}

+ (NSString *)repackPak:(NSString *)pakPath override:(NSString *)overrideDir output:(NSString *)outPak {
    return [NSString stringWithFormat:@"[stub] repack %@ override=%@ -> %@", pakPath.lastPathComponent, overrideDir.lastPathComponent, outPak.lastPathComponent];
}

+ (NSString *)compileLua:(NSString *)srcPath out:(NSString *)outPath {
    return [NSString stringWithFormat:@"[stub] compile %@ -> %@", srcPath.lastPathComponent, outPath.lastPathComponent];
}

+ (NSString *)decompileLua:(NSString *)srcPath out:(NSString *)outPath {
    return [NSString stringWithFormat:@"[stub] decompile %@ -> %@", srcPath.lastPathComponent, outPath.lastPathComponent];
}

@end

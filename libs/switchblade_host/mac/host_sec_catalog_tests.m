static void test_catalog_count_changed(void *ctx, const uint8_t *path, uint32_t len) {
    (void)path;
    (void)len;
    (*(uint32_t *)ctx)++;
}

// Exercise the production scanner without enumerating installed or running applications.
static void test_finder_catalog(NSString *tmp_root) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *core = [tmp_root stringByAppendingPathComponent:@"CoreServices"];
    NSString *apps = [tmp_root stringByAppendingPathComponent:@"Applications"];
    NSString *finder = [core stringByAppendingPathComponent:@"Finder.app"];
    NSString *contents = [finder stringByAppendingPathComponent:@"Contents"];
    NSString *resources = [contents stringByAppendingPathComponent:@"Resources"];
    NSString *cache = [tmp_root stringByAppendingPathComponent:@"catalog.tsv"];
    const char *path = cache.fileSystemRepresentation;
    uint8_t buf[8192];

    SEC_CHECK([fm createDirectoryAtPath:[core stringByAppendingPathComponent:@"Dock.app"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK(scan_app_roots(core, @[], nil, NO, NULL, 0, 0, buf, sizeof(buf), NULL, NULL) == 0);
    SEC_CHECK([fm createDirectoryAtPath:resources withIntermediateDirectories:YES attributes:nil error:nil]);
    NSDictionary *info = @{@"CFBundleIdentifier": @"com.apple.finder", @"CFBundleIconFile": @"Finder.icns"};
    SEC_CHECK([info writeToFile:[contents stringByAppendingPathComponent:@"Info.plist"] atomically:YES]);
    SEC_CHECK([fm createFileAtPath:[resources stringByAppendingPathComponent:@"Finder.icns"] contents:nil attributes:nil]);
    SEC_CHECK([fm createDirectoryAtPath:apps withIntermediateDirectories:YES attributes:nil error:nil]);

    // Cold start with no Applications roots, then a cached refresh and a manual reload with a link.
    char canonical[PATH_MAX];
    SEC_CHECK(realpath(finder.fileSystemRepresentation, canonical) != NULL);
    NSString *prefix = [NSString stringWithFormat:@"%@\t%s\t%@\tcom.apple.finder\tFinder\t\t\t1\t1\t0\t",
                        finder, canonical, core];
    for (int pass = 0; pass < 3; pass++) {
        if (pass == 1) {
            SEC_CHECK([fm fileExistsAtPath:cache]);
            SEC_CHECK([fm createSymbolicLinkAtPath:[apps stringByAppendingPathComponent:@"Alias.app"]
                               withDestinationPath:finder error:nil]);
        }
        NSArray *roots = pass == 0 ? @[] : @[@[apps, @3]];
        uint64_t n = scan_app_roots(core, roots, nil, NO, (const uint8_t *)path, strlen(path), pass == 2,
                                    buf, sizeof(buf), NULL, NULL);
        NSString *rows = [[NSString alloc] initWithBytes:buf length:n encoding:NSUTF8StringEncoding];
        SEC_CHECK([rows hasPrefix:prefix]);
        SEC_CHECK([rows componentsSeparatedByString:@"\n"].count == 2 && [rows hasSuffix:@"\n"]);
    }

    // Running foreground .app outside standard roots is included at priority 0, while
    // non-.app, /System/Library/, and /.Trash/ paths are ignored, and it drops once quit.
    NSString *proj = [tmp_root stringByAppendingPathComponent:@"project"];
    NSString *tool = [proj stringByAppendingPathComponent:@"Demo Tool.app"];
    NSString *toolContents = [tool stringByAppendingPathComponent:@"Contents"];
    SEC_CHECK([fm createDirectoryAtPath:toolContents withIntermediateDirectories:YES attributes:nil error:nil]);
    NSDictionary *toolInfo = @{@"CFBundleIdentifier": @"com.example.demo-tool", @"CFBundleName": @"Demo Tool"};
    SEC_CHECK([toolInfo writeToFile:[toolContents stringByAppendingPathComponent:@"Info.plist"] atomically:YES]);
    char toolCanon[PATH_MAX];
    SEC_CHECK(realpath(tool.fileSystemRepresentation, toolCanon) != NULL);
    NSString *toolCanonStr = [NSString stringWithUTF8String:toolCanon];
    NSSet<NSString *> *extras = [NSSet setWithArray:@[
        toolCanonStr,
        [NSString stringWithUTF8String:canonical],
        @"/System/Library/CoreServices/Dock.app",
        [tmp_root stringByAppendingPathComponent:@".Trash/Gone.app"],
        [proj stringByAppendingPathComponent:@"not-an-app"],
    ]];
    uint64_t en = scan_app_roots(core, @[@[apps, @3]], extras, NO, (const uint8_t *)path, strlen(path), 0,
                                 buf, sizeof(buf), NULL, NULL);
    NSString *erows = [[NSString alloc] initWithBytes:buf length:en encoding:NSUTF8StringEncoding];
    SEC_CHECK([erows componentsSeparatedByString:@"\n"].count == 3 && [erows hasSuffix:@"\n"]);
    SEC_CHECK([erows containsString:@"\tcom.example.demo-tool\tDemo Tool\t\t\t0\t0\t0\t"]);
    // Once it quits (no longer in extras), the next scan omits it.
    uint64_t qn = scan_app_roots(core, @[@[apps, @3]], nil, NO, (const uint8_t *)path, strlen(path), 0,
                                 buf, sizeof(buf), NULL, NULL);
    NSString *qrows = [[NSString alloc] initWithBytes:buf length:qn encoding:NSUTF8StringEncoding];
    SEC_CHECK([qrows componentsSeparatedByString:@"\n"].count == 2);
    SEC_CHECK(![qrows containsString:@"com.example.demo-tool"]);

    // Finder's Go destinations in Finder.app/Contents/Applications are discovered (including
    // against an existing warm cache) without recursing into subdirectories or other apps.
    NSString *finderApps = [contents stringByAppendingPathComponent:@"Applications"];
    NSString *airdrop = [finderApps stringByAppendingPathComponent:@"AirDrop.app"];
    NSString *airdropRes = [airdrop stringByAppendingPathComponent:@"Contents/Resources"];
    SEC_CHECK([fm createDirectoryAtPath:airdropRes withIntermediateDirectories:YES attributes:nil error:nil]);
    NSDictionary *airdropInfo = @{
        @"CFBundleIdentifier": @"com.apple.finder.Open-AirDrop",
        @"CFBundleDisplayName": @"AirDrop",
        @"CFBundleName": @"AirDrop",
        @"CFBundleIconFile": @"OpenAirDropAppIcon",
        @"LSUIElement": @YES,
    };
    SEC_CHECK([airdropInfo writeToFile:[airdrop stringByAppendingPathComponent:@"Contents/Info.plist"] atomically:YES]);
    SEC_CHECK([fm createFileAtPath:[airdropRes stringByAppendingPathComponent:@"OpenAirDropAppIcon.icns"]
                          contents:nil attributes:nil]);

    NSString *icloud = [finderApps stringByAppendingPathComponent:@"iCloud Drive.app"];
    NSString *icloudRes = [icloud stringByAppendingPathComponent:@"Contents/Resources"];
    SEC_CHECK([fm createDirectoryAtPath:icloudRes withIntermediateDirectories:YES attributes:nil error:nil]);
    NSDictionary *icloudInfo = @{
        @"CFBundleIdentifier": @"com.apple.finder.Open-iCloudDrive",
        @"CFBundleDisplayName": @"iCloud Drive",
        @"CFBundleName": @"iCloud Drive",
        @"CFBundleIconName": @"OpenICloudDriveAppIcon",
        @"LSUIElement": @YES,
    };
    SEC_CHECK([icloudInfo writeToFile:[icloud stringByAppendingPathComponent:@"Contents/Info.plist"] atomically:YES]);
    SEC_CHECK([fm createFileAtPath:[icloudRes stringByAppendingPathComponent:@"Assets.car"]
                          contents:nil attributes:nil]);

    // Ignored: dot-hidden entry, nested subdirectory, and another app's Contents/Applications.
    SEC_CHECK([fm createDirectoryAtPath:[finderApps stringByAppendingPathComponent:@".Hidden.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[finderApps stringByAppendingPathComponent:@"Sub/Nested.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[core stringByAppendingPathComponent:@"Dock.app/Contents/Applications/DockHelper.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    NSString *other = [apps stringByAppendingPathComponent:@"Other.app"];
    SEC_CHECK([fm createDirectoryAtPath:[other stringByAppendingPathComponent:@"Contents/Applications/Helper.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    NSDictionary *otherInfo = @{@"CFBundleIdentifier": @"com.example.other", @"CFBundleName": @"Other"};
    SEC_CHECK([otherInfo writeToFile:[other stringByAppendingPathComponent:@"Contents/Info.plist"] atomically:YES]);

    // A symlink in Applications must not displace the canonical Finder destination path.
    SEC_CHECK([fm createSymbolicLinkAtPath:[apps stringByAppendingPathComponent:@"AirDrop Link.app"]
                       withDestinationPath:airdrop error:nil]);

    char airdropCanon[PATH_MAX];
    char icloudCanon[PATH_MAX];
    SEC_CHECK(realpath(airdrop.fileSystemRepresentation, airdropCanon) != NULL);
    SEC_CHECK(realpath(icloud.fileSystemRepresentation, icloudCanon) != NULL);
    NSString *airdropPrefix = [NSString stringWithFormat:@"%@\t%s\t%@\tcom.apple.finder.Open-AirDrop\tAirDrop\t\t\t1\t1\t0\t",
                               airdrop, airdropCanon, finderApps];
    NSString *icloudPrefix = [NSString stringWithFormat:@"%@\t%s\t%@\tcom.apple.finder.Open-iCloudDrive\tiCloud Drive\t\t\t1\t1\t0\t",
                              icloud, icloudCanon, finderApps];

    // Pass 0: warm cache from before Finder destinations existed; pass 1: cached hit; pass 2: forced reload.
    for (int pass = 0; pass < 3; pass++) {
        uint32_t changedCount = 0;
        uint64_t fn = scan_app_roots(core, @[@[apps, @3]], nil, NO, (const uint8_t *)path, strlen(path),
                                     pass == 2, buf, sizeof(buf), test_catalog_count_changed, &changedCount);
        NSString *frows = [[NSString alloc] initWithBytes:buf length:fn encoding:NSUTF8StringEncoding];
        SEC_CHECK([frows componentsSeparatedByString:@"\n"].count == 5 && [frows hasSuffix:@"\n"]);
        SEC_CHECK([frows hasPrefix:prefix]);
        SEC_CHECK([frows containsString:airdropPrefix]);
        SEC_CHECK([frows containsString:icloudPrefix]);
        SEC_CHECK([frows containsString:@"\tcom.example.other\tOther\t\t\t3\t0\t0\t"]);
        SEC_CHECK(![frows containsString:@"AirDrop Link"]);
        SEC_CHECK(![frows containsString:@".Hidden"]);
        SEC_CHECK(![frows containsString:@"Nested"]);
        SEC_CHECK(![frows containsString:@"DockHelper"]);
        SEC_CHECK(![frows containsString:@"Helper"]);
        if (pass == 0) SEC_CHECK(changedCount == 3u);
        else SEC_CHECK(changedCount == 0u);
    }

    // Xcode's direct nested tools in Contents/Applications and Contents/Developer/Applications
    // are discovered (including renamed Xcode-beta.app installs and warm-cache upgrades), while
    // other apps, dot-hidden entries, deeper subdirectories, and nested Xcode copies are ignored.
    void (^makeApp)(NSString *, NSDictionary *) = ^(NSString *appPath, NSDictionary *plist) {
        NSString *c = [appPath stringByAppendingPathComponent:@"Contents"];
        SEC_CHECK([fm createDirectoryAtPath:c withIntermediateDirectories:YES attributes:nil error:nil]);
        SEC_CHECK([plist writeToFile:[c stringByAppendingPathComponent:@"Info.plist"] atomically:YES]);
    };

    NSString *xcode = [apps stringByAppendingPathComponent:@"Xcode.app"];
    makeApp(xcode, @{@"CFBundleIdentifier": @"com.apple.dt.Xcode", @"CFBundleName": @"Xcode"});
    NSString *homeApps = [tmp_root stringByAppendingPathComponent:@"HomeApplications"];
    NSString *xcodeBeta = [homeApps stringByAppendingPathComponent:@"Xcode-beta.app"];
    makeApp(xcodeBeta, @{@"CFBundleIdentifier": @"com.apple.dt.Xcode", @"CFBundleName": @"Xcode"});

    // Seed the cache with Xcode.app and Xcode-beta.app before their nested tools exist.
    uint8_t xbuf[16384];
    NSArray *xroots = @[@[apps, @3], @[homeApps, @1]];
    uint64_t seedN = scan_app_roots(core, xroots, nil, NO, (const uint8_t *)path, strlen(path),
                                    0, xbuf, sizeof(xbuf), NULL, NULL);
    NSString *seedRows = [[NSString alloc] initWithBytes:xbuf length:seedN encoding:NSUTF8StringEncoding];
    SEC_CHECK([seedRows componentsSeparatedByString:@"\n"].count == 7 && [seedRows hasSuffix:@"\n"]);

    NSString *xcodeApps = [xcode stringByAppendingPathComponent:@"Contents/Applications"];
    NSString *xcodeDevApps = [xcode stringByAppendingPathComponent:@"Contents/Developer/Applications"];
    NSString *deviceHub = [xcodeApps stringByAppendingPathComponent:@"DeviceHub.app"];
    NSString *instruments = [xcodeApps stringByAppendingPathComponent:@"Instruments.app"];
    NSString *simulator = [xcodeDevApps stringByAppendingPathComponent:@"Simulator.app"];
    NSString *fileMerge = [xcodeBeta stringByAppendingPathComponent:@"Contents/Applications/FileMerge.app"];
    makeApp(deviceHub, @{
        @"CFBundleIdentifier": @"com.apple.dt.Devices",
        @"CFBundleDisplayName": @"Device Hub",
        @"CFBundleName": @"DeviceHub",
    });
    makeApp(instruments, @{@"CFBundleIdentifier": @"com.apple.dt.Instruments", @"CFBundleName": @"Instruments"});
    makeApp(simulator, @{@"CFBundleIdentifier": @"com.apple.iphonesimulator", @"CFBundleName": @"Simulator"});
    makeApp(fileMerge, @{@"CFBundleIdentifier": @"com.apple.FileMerge", @"CFBundleName": @"FileMerge"});

    // Direct child claiming com.apple.dt.Xcode must not trigger a second level of descent.
    NSString *innerXcode = [xcodeApps stringByAppendingPathComponent:@"InnerXcode.app"];
    makeApp(innerXcode, @{@"CFBundleIdentifier": @"com.apple.dt.Xcode", @"CFBundleName": @"InnerXcode"});
    makeApp([innerXcode stringByAppendingPathComponent:@"Contents/Applications/TooDeep.app"],
            @{@"CFBundleIdentifier": @"com.example.too-deep", @"CFBundleName": @"TooDeep"});

    // Ignored: dot-hidden entries, deeper subdirectories, and non-Xcode Contents/Developer/Applications.
    SEC_CHECK([fm createDirectoryAtPath:[xcodeApps stringByAppendingPathComponent:@".HiddenTool.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[xcodeApps stringByAppendingPathComponent:@"Sub/DeepTool.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[xcodeDevApps stringByAppendingPathComponent:@".HiddenDev.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[xcodeDevApps stringByAppendingPathComponent:@"Sub/DeepDev.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);
    SEC_CHECK([fm createDirectoryAtPath:[other stringByAppendingPathComponent:@"Contents/Developer/Applications/DevHelper.app/Contents"]
            withIntermediateDirectories:YES attributes:nil error:nil]);

    // Symlink in a lower-priority root must deduplicate against the canonical nested tool.
    SEC_CHECK([fm createSymbolicLinkAtPath:[homeApps stringByAppendingPathComponent:@"Instruments Link.app"]
                       withDestinationPath:instruments error:nil]);

    char devHubCanon[PATH_MAX], instCanon[PATH_MAX], simCanon[PATH_MAX], mergeCanon[PATH_MAX];
    SEC_CHECK(realpath(deviceHub.fileSystemRepresentation, devHubCanon) != NULL);
    SEC_CHECK(realpath(instruments.fileSystemRepresentation, instCanon) != NULL);
    SEC_CHECK(realpath(simulator.fileSystemRepresentation, simCanon) != NULL);
    SEC_CHECK(realpath(fileMerge.fileSystemRepresentation, mergeCanon) != NULL);
    NSString *devHubRow = [NSString stringWithFormat:@"%s\t%s\t%@\tcom.apple.dt.Devices\tDeviceHub\tDevice Hub\t\t3\t0\t0\t",
                           devHubCanon, devHubCanon, [[NSString stringWithUTF8String:devHubCanon] stringByDeletingLastPathComponent]];
    NSString *instRow = [NSString stringWithFormat:@"%s\t%s\t%@\tcom.apple.dt.Instruments\tInstruments\t\t\t3\t0\t0\t",
                         instCanon, instCanon, [[NSString stringWithUTF8String:instCanon] stringByDeletingLastPathComponent]];
    NSString *simRow = [NSString stringWithFormat:@"%s\t%s\t%@\tcom.apple.iphonesimulator\tSimulator\t\t\t3\t0\t0\t",
                        simCanon, simCanon, [[NSString stringWithUTF8String:simCanon] stringByDeletingLastPathComponent]];
    NSString *mergeRow = [NSString stringWithFormat:@"%s\t%s\t%@\tcom.apple.FileMerge\tFileMerge\t\t\t1\t0\t0\t",
                          mergeCanon, mergeCanon, [[NSString stringWithUTF8String:mergeCanon] stringByDeletingLastPathComponent]];

    // Pass 0: warm cache upgrade (5 new nested apps); pass 1: cached hit; pass 2: forced reload.
    for (int pass = 0; pass < 3; pass++) {
        uint32_t changedCount = 0;
        uint64_t xn = scan_app_roots(core, xroots, nil, NO, (const uint8_t *)path, strlen(path),
                                     pass == 2, xbuf, sizeof(xbuf), test_catalog_count_changed, &changedCount);
        NSString *xrows = [[NSString alloc] initWithBytes:xbuf length:xn encoding:NSUTF8StringEncoding];
        SEC_CHECK([xrows componentsSeparatedByString:@"\n"].count == 12 && [xrows hasSuffix:@"\n"]);
        SEC_CHECK([xrows containsString:devHubRow]);
        SEC_CHECK([xrows containsString:instRow]);
        SEC_CHECK([xrows containsString:simRow]);
        SEC_CHECK([xrows containsString:mergeRow]);
        SEC_CHECK([xrows containsString:@"\tcom.apple.dt.Xcode\tInnerXcode\t\t\t3\t0\t0\t"]);
        SEC_CHECK(![xrows containsString:@"TooDeep"]);
        SEC_CHECK(![xrows containsString:@".HiddenTool"]);
        SEC_CHECK(![xrows containsString:@"DeepTool"]);
        SEC_CHECK(![xrows containsString:@".HiddenDev"]);
        SEC_CHECK(![xrows containsString:@"DeepDev"]);
        SEC_CHECK(![xrows containsString:@"DevHelper"]);
        SEC_CHECK(![xrows containsString:@"DockHelper"]);
        SEC_CHECK(![xrows containsString:@"Helper"]);
        SEC_CHECK(![xrows containsString:@"Instruments Link"]);
        if (pass == 0) SEC_CHECK(changedCount == 5u);
        else SEC_CHECK(changedCount == 0u);
    }
}

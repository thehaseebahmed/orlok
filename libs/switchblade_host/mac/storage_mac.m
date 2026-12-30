// One cancellable, physical walk per selected folder. Only the largest two levels
// cross into the launcher. Names are never shell commands or persisted scan logs.
#if !__has_feature(objc_arc)
#error "libs/switchblade_host/mac requires -fobjc-arc"
#endif
#import <Foundation/Foundation.h>
#include "storage_directory.h"
#include "storage_cleanup.h"
#include <sys/mount.h>
#include "switchblade_internal.h"
#include "switchblade_mac_util.h"

static char storage_buf[512 * 1024];
static G2TsvSlot storage_slot = G2_TSV_SLOT_INIT(storage_buf, true);

@interface SBStorageEntry : NSObject
@property(nonatomic, copy) NSString *name;
@property(nonatomic) uint64_t bytes, inode;
@property(nonatomic) BOOL folder;
@property(nonatomic, strong) NSMutableArray<SBStorageEntry *> *children;
@end
@implementation SBStorageEntry
@end

static bool storage_current(uint64_t seq) {
    pthread_mutex_lock(&storage_slot.mu);
    bool current = storage_slot.seq == seq;
    pthread_mutex_unlock(&storage_slot.mu);
    return current;
}

static void storage_publish(uint64_t host, uint64_t seq, NSString *text) {
    if (g2_tsv_slot_store(&storage_slot, seq, text))
        switchblade_desktop_notify_host(host, SWITCHBLADE_MENU_STORAGE_READY);
}

static NSString *storage_field(NSString *name) {
    NSString *s = [name stringByReplacingOccurrencesOfString:@"\\" withString:@"\\\\"];
    s = [s stringByReplacingOccurrencesOfString:@"\t" withString:@"\\t"];
    s = [s stringByReplacingOccurrencesOfString:@"\r" withString:@"\\r"];
    return [s stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"];
}

@interface SBStorageScan : NSObject {
@public
    uint64_t host, seq, available, total, count, skipped, denied, unreadable, deep, entries;
    dev_t device;
    NSString *directory;
    bool failed;
    CFAbsoluteTime nextUpdate;
    NSMutableArray<SBStorageEntry *> *rows;
    CFMutableSetRef links;
    dispatch_group_t jobs;
    dispatch_semaphore_t helpers;
}
@end
@implementation SBStorageScan
- (void)dealloc { if (links) CFRelease(links); }
@end

// Reposition a growing folder in the bounded leaderboard. A folder that falls
// out is still owned by its running tasks and can re-enter as it grows.
static void storage_rank(NSMutableArray<SBStorageEntry *> *rows, NSUInteger limit, SBStorageEntry *item) {
    if (!item.name.length || (rows.count == limit && item.bytes < rows.lastObject.bytes)) return;
    if (item.folder) {
        if (rows.firstObject == item) return;
        [rows removeObjectIdenticalTo:item];
    }
    NSUInteger lo = 0, hi = rows.count;
    while (lo < hi) {
        NSUInteger mid = (lo + hi) / 2;
        SBStorageEntry *other = rows[mid];
        if (other.bytes > item.bytes || (other.bytes == item.bytes && [other.name compare:item.name] != NSOrderedDescending)) lo = mid + 1;
        else hi = mid;
    }
    if (lo == limit) return;
    [rows insertObject:item atIndex:lo];
    if (rows.count > limit) [rows removeLastObject];
}

// Only a screenful crosses the UI boundary during a walk. Always send the
// complete ranked list on completion, before releasing the native scan state.
static void storage_snapshot(SBStorageScan *s, NSString *status, NSString *measuring) {
    @autoreleasepool {
        BOOL scanning = measuring != nil;
        NSString *last = scanning ? storage_field(measuring) : [NSString stringWithFormat:@"%llu", s->entries];
        NSString *reasons = s->skipped ? [NSString stringWithFormat:@"\t%llu:%llu:%llu", s->denied, s->unreadable, s->deep] : @"";
        NSMutableString *result = [NSMutableString stringWithFormat:@"%llu\t%@\t%llu\t%llu\t%llu\t%llu\t%@%@\n",
            s->seq, status, s->total, s->count, s->skipped, s->available, last, reasons];
        NSUInteger limit = scanning ? MIN(s->rows.count, 32u) : s->rows.count;
        for (NSUInteger i = 0; i < limit; i++) {
            SBStorageEntry *item = s->rows[i];
            [result appendFormat:@"row\t%llu\t%d\t%@", item.bytes, item.folder, storage_field(item.name)];
            if (!scanning && item.inode && storage_cleanup_path([s->directory stringByAppendingPathComponent:item.name], NSHomeDirectory()))
                [result appendFormat:@"\t%d\t%llu", s->device, item.inode];
            [result appendString:@"\n"];
        }
        for (NSUInteger i = 0; i < MIN(limit, 48u); i++) {
            for (SBStorageEntry *child in s->rows[i].children)
                [result appendFormat:@"%lu\t%llu\t%d\t%@\n", (unsigned long)i, child.bytes, child.folder, storage_field(child.name)];
        }
        storage_publish(s->host, s->seq, result);
    }
}

typedef struct { uint64_t bytes, count, skipped, denied, unreadable, deep; } StorageDelta;

enum { STORAGE_SKIP_DENIED, STORAGE_SKIP_UNREADABLE, STORAGE_SKIP_DEEP };

static void storage_skip(StorageDelta *delta, int reason) {
    delta->skipped++;
    if (reason == STORAGE_SKIP_DENIED) delta->denied++;
    else if (reason == STORAGE_SKIP_UNREADABLE) delta->unreadable++;
    else delta->deep++;
}

static int storage_skip_reason(int err) {
    return (err == EACCES || err == EPERM) ? STORAGE_SKIP_DENIED : STORAGE_SKIP_UNREADABLE;
}

// Below the second level, each worker accumulates a batch of file metadata
// without locks or per-file objects. Only merge at a batch or subtree boundary.
static void storage_merge(SBStorageScan *s, SBStorageEntry *row, SBStorageEntry *child, StorageDelta delta, bool newRow) {
    @synchronized (s) {
        s->count += delta.count;
        s->total += delta.bytes;
        s->skipped += delta.skipped;
        s->denied += delta.denied;
        s->unreadable += delta.unreadable;
        s->deep += delta.deep;
        if (newRow) s->entries++;
        if (row) {
            row.bytes += delta.bytes;
            storage_rank(s->rows, 512, row);
            if (child && delta.bytes) {
                child.bytes += delta.bytes;
                storage_rank(row.children, 12, child);
            }
        }
        CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
        if (now >= s->nextUpdate && s->rows.count && s->total) {
            s->nextUpdate = now + 0.20;
            storage_snapshot(s, @"scan", row.name ?: @"");
        }
    }
}

// All jobs are on one device. Store raw inode values rather than allocating a
// Foundation object for each hard link in large package caches.
static bool storage_duplicate(SBStorageScan *s, ino_t ino) {
    const void *key = (const void *)(uintptr_t)ino;
    @synchronized (s) {
        if (CFSetContainsValue(s->links, key)) {
            s->count++; // A second name was visited, but its blocks are charged only once.
            return true;
        }
        CFSetAddValue(s->links, key);
        return false;
    }
}

static const int storage_open_flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;

static void storage_descend(SBStorageScan *s, int fd, unsigned depth, SBStorageEntry *row, SBStorageEntry *child, StorageDelta *batch);

static void storage_subtree(SBStorageScan *s, int fd, unsigned depth, SBStorageEntry *row, SBStorageEntry *child) {
    StorageDelta batch = {0};
    storage_descend(s, fd, depth, row, child, &batch);
    if (batch.count || batch.skipped) storage_merge(s, row, child, batch, false);
}

// Never wait for a helper while holding a directory. Spare workers can take
// subtrees at any depth (Home often has one dominant deep package cache).
static void storage_schedule(SBStorageScan *s, int fd, unsigned depth, SBStorageEntry *row, SBStorageEntry *child, StorageDelta *batch) {
    if (dispatch_semaphore_wait(s->helpers, DISPATCH_TIME_NOW) == 0) {
        dispatch_group_async(s->jobs, dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
            StorageDatalessGuard guard = storage_dataless_enter();
            @autoreleasepool { storage_subtree(s, fd, depth, row, child); }
            storage_dataless_leave(guard);
            dispatch_semaphore_signal(s->helpers);
        });
    } else if (depth <= 2) {
        storage_subtree(s, fd, depth, row, child);
    } else {
        storage_descend(s, fd, depth, row, child, batch);
    }
}

static void storage_visible(SBStorageScan *s, const StorageLeaf *leaf, int subdir,
                            unsigned depth, SBStorageEntry *parent) {
    @autoreleasepool {
        SBStorageEntry *item = [SBStorageEntry new];
        item.name = [NSString stringWithUTF8String:leaf->name];
        item.folder = leaf->folder;
        item.inode = (leaf->regular || leaf->folder) ? leaf->inode : 0;
        if (depth == 0 && item.folder) item.children = [NSMutableArray array];
        SBStorageEntry *row = depth == 0 ? item : parent;
        SBStorageEntry *child = depth == 0 ? nil : item;
        storage_merge(s, row, child, (StorageDelta){leaf->bytes, 1, 0, 0, 0, 0}, depth == 0);
        if (subdir >= 0) storage_schedule(s, subdir, depth + 1, row, child, NULL);
    }
}

static void storage_descend(SBStorageScan *s, int fd, unsigned depth, SBStorageEntry *row, SBStorageEntry *child, StorageDelta *batch) {
    if (!storage_current(s->seq)) { close(fd); return; }
    __block unsigned seen = 0;
    bool ok = storage_read_directory(fd, ^bool(const StorageLeaf *leaf) {
        int err = leaf ? 0 : errno;
        if ((++seen & 255) == 0 && !storage_current(s->seq)) return false;
        if (!leaf) { storage_skip(batch, storage_skip_reason(err)); return true; }
        if (leaf->device != s->device || leaf->mount) return true;
        int subdir = -1;
        if (leaf->folder) {
            if (storage_leaf_skip_dataless(leaf)) { storage_skip(batch, STORAGE_SKIP_UNREADABLE); return true; }
            if (depth >= 256) { storage_skip(batch, STORAGE_SKIP_DEEP); return true; }
            subdir = openat(fd, leaf->name, storage_open_flags);
            if (subdir < 0) { storage_skip(batch, storage_skip_reason(errno)); return true; }
        } else if (leaf->linked && storage_duplicate(s, leaf->inode)) {
            return true;
        }
        if (depth < 2) {
            storage_visible(s, leaf, subdir, depth, row);
            return true;
        }
        batch->bytes += leaf->bytes;
        batch->count++;
        if (batch->count >= 512) {
            storage_merge(s, row, child, *batch, false);
            *batch = (StorageDelta){0};
        }
        if (subdir >= 0) storage_schedule(s, subdir, depth + 1, row, child, batch);
        return true;
    });
    if (!ok) {
        storage_skip(batch, storage_skip_reason(errno));
        if (!depth) s->failed = true;
    }
    close(fd);
}

static void storage_walk(uint64_t host, uint64_t seq, NSString *root) {
    if (!storage_current(seq)) return;
    SBStorageScan *s = [SBStorageScan new];
    s->host = host;
    s->seq = seq;
    StorageDatalessGuard guard = storage_dataless_enter();
    struct stat base;
    int fd = storage_open_root(root.fileSystemRepresentation, storage_open_flags, &base);
    if (fd < 0) {
        int reason = storage_skip_reason(errno);
        StorageDelta delta = {0};
        storage_skip(&delta, reason);
        s->skipped = delta.skipped;
        s->denied = delta.denied;
        s->unreadable = delta.unreadable;
        s->deep = delta.deep;
        storage_snapshot(s, @"error", nil);
        storage_dataless_leave(guard);
        return;
    }
    struct statfs volume;
    if (fstatfs(fd, &volume) == 0) s->available = (uint64_t)volume.f_bavail * volume.f_bsize;
    s->device = base.st_dev;
    s->directory = [root hasPrefix:@"/System/Volumes/Data/"] ? [root substringFromIndex:@"/System/Volumes/Data".length] : root;
    s->rows = [NSMutableArray array];
    s->links = CFSetCreateMutable(NULL, 0, NULL);
    s->jobs = dispatch_group_create();
    // Limit cooperative work to six lanes including this one, even for a
    // directory containing hundreds of thousands of tiny packages.
    s->helpers = dispatch_semaphore_create(5);
    s->nextUpdate = CFAbsoluteTimeGetCurrent() + 0.075;
    storage_subtree(s, fd, 0, nil, nil);
    dispatch_group_wait(s->jobs, DISPATCH_TIME_FOREVER);
    if (storage_current(seq)) storage_snapshot(s, s->failed ? @"error" : @"done", nil);
    storage_dataless_leave(guard);
}

uint64_t switchblade_mac_storage_scan(uint64_t host, const uint8_t *path, uint64_t len) {
    uint64_t seq = g2_tsv_slot_next_seq(&storage_slot);
    if (!len || !path || len > 4096 || path[0] != '/' || memchr(path, 0, len)) return 0;
    uint64_t target = switchblade_desktop_live_host(host);
    NSString *root = [[NSString alloc] initWithBytes:path length:(NSUInteger)len encoding:NSUTF8StringEncoding];
    if (!root || !target) return 0;
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = g2_serial_queue("switchblade.storage", QOS_CLASS_UTILITY); });
    dispatch_async(queue, ^{
        @autoreleasepool { storage_walk(target, seq, root); }
    });
    return seq;
}

uint64_t switchblade_mac_storage_read(uint64_t host, uint8_t *buf, uint64_t cap) {
    (void)host;
    return g2_tsv_slot_read(&storage_slot, buf, cap, true);
}

uint64_t switchblade_mac_storage_trash(uint64_t host, const uint8_t *bytes, uint64_t len) {
    uint64_t target = switchblade_desktop_live_host(host);
    if (!target || !bytes || !len || len > 512 * 1024 || memchr(bytes, 0, len)) return 0;
    NSString *text = [[NSString alloc] initWithBytes:bytes length:len encoding:NSUTF8StringEncoding];
    NSArray<NSString *> *records = [text componentsSeparatedByString:@"\n"];
    if (!records.count || records.count > 512) return 0;
    uint64_t seq = g2_tsv_slot_next_seq(&storage_slot);
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        @autoreleasepool {
            NSString *result = storage_recycle(records, NSHomeDirectory(), ^BOOL(NSURL *url) {
                return [NSFileManager.defaultManager trashItemAtURL:url resultingItemURL:nil error:nil];
            });
            storage_publish(target, seq, [NSString stringWithFormat:@"%llu\ttrash\t%@\n", seq, result]);
        }
    });
    return seq;
}

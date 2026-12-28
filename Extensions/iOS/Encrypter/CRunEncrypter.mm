#import "CRunEncrypter.h"
#import "CActExtension.h"
#import "CRun.h"
#import "../../OFEEncrypter/FusionFiles.h"
#include "../../OFEEncrypter/CAPI.h"
#include <string.h>
#include <stdlib.h>
#include <unistd.h>

namespace {
EncryptionResult readChunk(void* context, uint8_t* data, size_t capacity, size_t* count) {
    NSInputStream* input = (NSInputStream*)context;
    NSInteger n = [input read:data maxLength:capacity];
    if (n < 0 || (n == 0 && input.streamStatus != NSStreamStatusAtEnd))
        return ENCRYPTION_IO_ERROR;
    *count = (size_t)n;
    return ENCRYPTION_OK;
}

EncryptionResult writeChunk(void* context, const uint8_t* data, size_t size) {
    return fwrite(data, 1, size, (FILE*)context) == size ? ENCRYPTION_OK : ENCRYPTION_IO_ERROR;
}

NSURL* externalURL(NSString* name) {
    if ([name hasPrefix:@"file://"]) return [NSURL URLWithString:name];
    if ([name containsString:@"File Provider Storage"]) return [NSURL fileURLWithPath:name];
    return nil;
}

void process(CRunApp* app, bool encrypt, NSString* source, NSString* destination, NSString* password) {
    NSData* text = [password dataUsingEncoding:NSUTF16LittleEndianStringEncoding];
    uint8_t key[ENCRYPTION_AES_KEY_SIZE], iv[ENCRYPTION_AES_IV_SIZE];
    if (!text || Encryption_DeriveKeyAndIv(text.bytes, text.length, key, iv) != ENCRYPTION_OK) return;

    NSString* target = ofe::apple::writePath(app, destination);
    if (!target.length) return;
    NSURL* from = externalURL(source);
    NSURL* to = externalURL(destination);
    BOOL reading = [from startAccessingSecurityScopedResource];
    BOOL writing = [to startAccessingSecurityScopedResource];
    @try {
        NSString* path = from ? from.path : ofe::apple::localPath(app, source);
        NSInputStream* input = nil;
        if (path) {
            input = [NSInputStream inputStreamWithFileAtPath:path];
        } else {
            NSData* resource = [app loadResourceData:source];
            if (resource) input = [NSInputStream inputStreamWithData:resource];
        }
        if (!input) return;

        // Keep the destination intact until final padding, writes and close have succeeded.
        NSString* pattern = [target.stringByDeletingLastPathComponent
                             stringByAppendingPathComponent:@".encrypter-XXXXXX"];
        char* temp = strdup(pattern.fileSystemRepresentation);
        if (!temp) return;
        int fd = mkstemp(temp);
        if (fd < 0) {
            free(temp);
            return;
        }
        FILE* output = fdopen(fd, "wb");
        bool complete = false;
        @try {
            if (!output) return;
            [input open];
            auto transform = encrypt ? Encryption_EncryptReader : Encryption_DecryptReader;
            complete = transform(key, iv, readChunk, input, writeChunk, output) == ENCRYPTION_OK;
        } @finally {
            [input close];
            if (output) {
                if (fclose(output) != 0) complete = false;
            } else {
                close(fd);
            }
            if (!complete || rename(temp, target.fileSystemRepresentation) != 0) unlink(temp);
            free(temp);
        }
    } @finally {
        if (writing) [to stopAccessingSecurityScopedResource];
        if (reading) [from stopAccessingSecurityScopedResource];
    }
}
}

@implementation CRunEncrypter
- (BOOL)createRunObject:(CFile*)file withCOB:(CCreateObjectInfo*)cob andVersion:(int)version {
    return YES;
}

- (void)action:(int)number withActExtension:(CActExtension*)action {
    if (number != 0 && number != 1) return;
    @autoreleasepool {
        // The exporter replaces rhTempString when it reads the next filename.
        NSString* source = [[[action getParamFilename2:rh withNum:0] copy] autorelease];
        NSString* destination = [[[action getParamFilename2:rh withNum:1] copy] autorelease];
        NSString* password = [action getParamExpString:rh withNum:2];
        if (source.length && destination.length)
            process(rh->rhApp, number == 0, source, destination, password ?: @"");
    }
}
@end

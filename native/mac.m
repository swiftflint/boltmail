#import "mac.h"
#include "file_drop.h"
#include "haptics.h"
#include "live_resize.h"
#import <UserNotifications/UserNotifications.h>
#import <dispatch/dispatch.h>
#include <math.h>

@interface BMDesktop : NSVisualEffectView <NSTextInputClient, NSDraggingDestination>
@property(nonatomic) int64_t fileEditor;
@property(nonatomic, copy) NSString *marked;
@property(nonatomic, strong) NSTrackingArea *tracking;
@end

@interface BMWindow : NSWindow {
    BOOL trackingHeader;
}
@end

@interface BMDelegate : NSObject <NSWindowDelegate, NSApplicationDelegate, UNUserNotificationCenterDelegate>
@end

static BOOL recordingKeys;
static NSWindow *window;
static BMDesktop *desktop;
static BMDelegate *delegate;
static NSEvent *downEvent;
static NSCursor *cursor;
static CGFloat controlRight;
static CGFloat scrollRemainder, horizontalRemainder;
static int scrollAxis;
static BOOL horizontalStarted;
static const short wakeCode = 3102;
enum { CAP = 64 };
static Input events[CAP];
static NSData *payload[CAP];
static unsigned head, length;

// Managed only on the AppKit thread. The system chooses a performer for
// the current input device and the user's trackpad preferences.
static struct BMHaptics feedback;
static BMLiveResize liveResize;
static NSString *const muteFeedback = @"BoltmailDisableHaptics";

static int64_t feedback_time(void) { return (int64_t)(CACurrentMediaTime() * 1000.0); }

static void play_feedback(NSHapticFeedbackPattern pattern) {
    if (NSApp.isActive && window.isKeyWindow) {
        [NSHapticFeedbackManager.defaultPerformer performFeedbackPattern:pattern
            performanceTime:NSHapticFeedbackPerformanceTimeNow];
    }
}

int32_t bm_haptic(int32_t command) {
    @autoreleasepool {
        if (command == BM_HAPTIC_TOGGLE) {
            feedback.disabled = !feedback.disabled;
            feedback.live = false;
            [NSUserDefaults.standardUserDefaults setBool:feedback.disabled forKey:muteFeedback];
            command = BM_HAPTIC_LEVEL;
        }
        if (command >= BM_HAPTIC_ALIGN && command <= BM_HAPTIC_CONFIRM && bm_pulse(&feedback, feedback_time(), 80)) {
            play_feedback(command == BM_HAPTIC_ALIGN ? NSHapticFeedbackPatternAlignment :
                command == BM_HAPTIC_LEVEL ? NSHapticFeedbackPatternLevelChange : NSHapticFeedbackPatternGeneric);
        }
        return !feedback.disabled;
    }
}

static void enqueue(Input e, NSString *text) {
    if (length && (e.kind == BM_MOVE || e.kind == BM_RESIZE || e.kind == BM_WHEEL)) {
        Input *last = &events[(head + length - 1) % CAP];
        if (last->kind == e.kind) {
            if (e.kind == BM_WHEEL) e.delta += last->delta;
            *last = e;
            return;
        }
    }
    if (length >= CAP) return;
    unsigned slot = (head + length++) % CAP;
    events[slot] = e;
    payload[slot] = text.length ? [text dataUsingEncoding:NSUTF8StringEncoding] : nil;
}

static void notify(void) {
    @autoreleasepool {
        NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
            modifierFlags:0 timestamp:0 windowNumber:0 context:nil subtype:wakeCode data1:0 data2:0];
        [NSApp postEvent:event atStart:NO];
    }
}

static void resize(void) {
    NSSize s = desktop.bounds.size;
    if (s.width < 1 || s.height < 1) return;
    // The titlebar can change with the OS version, display or full screen.
    // Send the public AppKit measurements along with the size in points.
    NSRect controls = bm_measure_controls();
    controlRight = NSIsEmptyRect(controls) ? 88 : NSMaxX(controls);
    Input size = {.kind=BM_RESIZE, .x=(int64_t)ceil(NSMaxX(controls)),
        .y=(int64_t)round(NSMidY(controls)), .width=(int64_t)ceil(s.width), .height=(int64_t)ceil(s.height)};
    if (!bm_live_size(&liveResize, size)) enqueue(size, nil);
}

static int modifiers(NSEvent *e) {
    NSEventModifierFlags f = e.modifierFlags;
    return ((f & NSEventModifierFlagCommand) ? BM_CTRL : 0) |
           ((f & NSEventModifierFlagShift) ? BM_SHIFT : 0) |
           ((f & NSEventModifierFlagOption) ? BM_ALT : 0) |
           ((NSEvent.pressedMouseButtons & 1) ? BM_BUTTON : 0);
}

static void pointer_event(NSEvent *event, int kind, int delta) {
    NSPoint pos = [desktop convertPoint:event.locationInWindow fromView:nil];
    enqueue((Input){.kind=kind, .x=(int64_t)floor(pos.x), .y=(int64_t)floor(pos.y),
                    .mods=modifiers(event), .delta=delta}, nil);
}

static int logical_key(NSEvent *event) {
    switch (event.keyCode) {
        case 36: case 76: return 13;
        case 48: return 9;
        case 51: return 8;
        case 53: return 27;
        case 115: return BM_HOME;
        case 116: return BM_PGUP;
        case 117: return 127;
        case 119: return BM_END;
        case 121: return BM_PGDOWN;
        case 122: return BM_F1;
        case 120: return BM_MENU + 1;   // F2
        case 99: return BM_MENU + 2;
        case 118: return BM_MENU + 3;
        case 96: return BM_MENU + 4;
        case 97: return BM_MENU + 5;
        case 98: return BM_MENU + 6;
        case 100: return BM_MENU + 7;
        case 101: return BM_MENU + 8;
        case 109: return BM_MENU + 9;
        case 103: return BM_MENU + 10;
        case 111: return BM_MENU + 11;  // F12
        case 123: return BM_LEFT;
        case 124: return BM_RIGHT;
        case 125: return BM_DOWN;
        case 126: return BM_UP;
    }
    NSString *chars = [event charactersByApplyingModifiers:0].lowercaseString;
    if (!chars.length) chars = event.charactersIgnoringModifiers.lowercaseString;
    if (!chars.length) return 0;
    unichar c = [chars characterAtIndex:0];
    if (c == '?') return '/';
    return c < 128 ? c : 0;
}

static void handle_key(NSEvent *event) {
    int key = logical_key(event), mods = modifiers(event);
    if ((mods & BM_CTRL) && key == BM_LEFT) key = BM_HOME;
    if ((mods & BM_CTRL) && key == BM_RIGHT) key = BM_END;
    NSString *text = nil;
    if (!(mods & BM_CTRL) && key >= 32 && key < 127) text = event.characters;
    enqueue((Input){.kind=BM_KEY, .key=key, .mods=mods, .delta=event.isARepeat ? -1 : 0}, text);
}

static NSString *plain(id value) {
    if ([value isKindOfClass:NSAttributedString.class]) return [value string];
    return [value isKindOfClass:NSString.class] ? value : @"";
}

@implementation BMWindow
// A unified NSToolbar may consume clicks on the blank space over our
// full-size content. Pass the app's header to its normal hit testing, while
// leaving window-edge resizing and the native traffic lights to AppKit.
- (void)sendEvent:(NSEvent *)event {
    NSEventType type = event.type;
    if (type == NSEventTypeLeftMouseDown) trackingHeader = NO;
    if (desktop && !self.attachedSheet &&
        (type == NSEventTypeLeftMouseDown || type == NSEventTypeRightMouseDown ||
         type == NSEventTypeMouseMoved)) {
        NSPoint p = [desktop convertPoint:event.locationInWindow fromView:nil];
        if (p.y >= 4 && p.y < 48 && p.x >= controlRight && p.x < NSWidth(desktop.bounds) - 4) {
            if (type == NSEventTypeMouseMoved) {
                [desktop mouseMoved:event];
            } else {
                if (!self.isKeyWindow) [self makeKeyAndOrderFront:nil];
                if (type == NSEventTypeLeftMouseDown) {
                    trackingHeader = YES;
                    [desktop mouseDown:event];
                } else [desktop rightMouseDown:event];
            }
            return;
        }
    }
    if (trackingHeader && downEvent) {
        if (type == NSEventTypeLeftMouseDragged) { [desktop mouseDragged:event]; return; }
        if (type == NSEventTypeLeftMouseUp) {
            trackingHeader = NO;
            [desktop mouseUp:event];
            return;
        }
    }
    [super sendEvent:event];
}
@end

@implementation BMDesktop
- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    // sendEvent: can keep AppKit in its tracking loop until mouse-up.
    // Rebuild the scene after the canvas has its new bounds, in this transaction.
    if (self == desktop && liveResize.tracking && !liveResize.drawing) {
        @autoreleasepool { resize(); }
    }
}
- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstResponder { return YES; }
- (BOOL)mouseDownCanMoveWindow { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { (void)event; return YES; }
- (NSView *)hitTest:(NSPoint)p {
    NSPoint here = [self convertPoint:p fromView:self.superview];
    return NSPointInRect(here, self.bounds) ? self : nil;
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)sender {
    NSPoint pos = [self convertPoint:sender.draggingLocation fromView:nil];
    BOOL inside = self.fileEditor == drop_zone.editor &&
        (sender.draggingSourceOperationMask & NSDragOperationCopy) &&
        drop_inside((int64_t)floor(pos.x), (int64_t)floor(pos.y));
    if (drop_highlight(inside)) notify();
    return inside ? NSDragOperationCopy : NSDragOperationNone;
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)sender {
    self.fileEditor = [sender.draggingPasteboard availableTypeFromArray:@[NSPasteboardTypeFileURL]]
        ? drop_zone.editor : 0;
    return [self draggingUpdated:sender];
}
- (BOOL)wantsPeriodicDraggingUpdates { return NO; }
- (void)draggingExited:(id<NSDraggingInfo>)sender {
    (void)sender;
    self.fileEditor = 0;
    if (drop_highlight(false)) notify();
}
- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)sender {
    return [self draggingUpdated:sender] == NSDragOperationCopy;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)sender {
    if (![self prepareForDragOperation:sender]) return NO;
    NSPasteboard *board = sender.draggingPasteboard;
    NSUInteger count = board.pasteboardItems.count;
    LocalFiles files = {0};
    BOOL valid = count > 0 && count <= DROP_LIMIT;
    if (count > DROP_LIMIT) files.count = DROP_LIMIT + 1;
    if (valid) {
        NSArray *urls = [board readObjectsForClasses:@[NSURL.class]
            options:@{NSPasteboardURLReadingFileURLsOnlyKey:@YES}];
        valid = urls.count == count;
        for (NSURL *url in urls) {
            NSString *host = url.host;
            NSData *path = [url.path dataUsingEncoding:NSUTF8StringEncoding];
            if (!valid || !url.isFileURL || (host.length && [host caseInsensitiveCompare:@"localhost"] != NSOrderedSame) ||
                !url.path.isAbsolutePath || !drop_append(&files, path.bytes, path.length)) {
                valid = NO;
                break;
            }
        }
    }
    drop_submit(files, valid);
    notify();
    return valid;
}
- (void)draggingEnded:(id<NSDraggingInfo>)sender { [self draggingExited:sender]; }
- (void)updateTrackingAreas {
    if (self.tracking) [self removeTrackingArea:self.tracking];
    self.tracking = [[NSTrackingArea alloc] initWithRect:NSZeroRect
        options:NSTrackingActiveInKeyWindow | NSTrackingInVisibleRect | NSTrackingMouseEnteredAndExited |
                NSTrackingMouseMoved | NSTrackingCursorUpdate
        owner:self userInfo:nil];
    [self addTrackingArea:self.tracking];
    [super updateTrackingAreas];
}
- (void)cursorUpdate:(NSEvent *)event { (void)event; [cursor set]; }
- (void)mouseExited:(NSEvent *)event {
    (void)event;
    [NSCursor.arrowCursor set];
    enqueue((Input){.kind=BM_MOVE, .x=-1, .y=-1}, nil);
}
- (void)mouseDown:(NSEvent *)event {
    [window makeFirstResponder:self];
    downEvent = event;
    int kind = event.modifierFlags & NSEventModifierFlagControl ? BM_SECONDARY :
               event.clickCount == 2 ? BM_DOUBLE : BM_PRIMARY;
    pointer_event(event, kind, 0);
}
- (void)rightMouseDown:(NSEvent *)event { pointer_event(event, BM_SECONDARY, 0); }
- (void)mouseUp:(NSEvent *)event { pointer_event(event, BM_RELEASE, 0); downEvent = nil; }
- (void)mouseMoved:(NSEvent *)event { pointer_event(event, BM_MOVE, 0); }
- (void)mouseDragged:(NSEvent *)event { pointer_event(event, BM_MOVE, 0); }
- (void)scrollWheel:(NSEvent *)event {
    NSEventPhase phase = event.phase;
    BOOL precise = event.hasPreciseScrollingDeltas;
    CGFloat dx = event.scrollingDeltaX, dy = event.scrollingDeltaY;
    if (phase & (NSEventPhaseBegan | NSEventPhaseMayBegin)) {
        scrollAxis = 0;
        horizontalRemainder = scrollRemainder = 0;
    }
    // Momentum belongs to the gesture that already switched. Never turn
    // it into a second switch or a vertical jump in the new mailbox.
    if (event.momentumPhase != NSEventPhaseNone && (scrollAxis == 1 || fabs(dx) > fabs(dy))) return;
    if (!scrollAxis || phase == NSEventPhaseNone) {
        if (dx == 0 && dy == 0) return;
        scrollAxis = fabs(dx) > fabs(dy) * 1.25 ? 1 : 2;
        horizontalStarted = NO;
    }
    if (scrollAxis == 1) {
        NSPoint pos = [desktop convertPoint:event.locationInWindow fromView:nil];
        horizontalRemainder -= dx * (precise ? 1 : 56);
        int delta = (int)horizontalRemainder;
        horizontalRemainder -= delta;
        int key = phase & NSEventPhaseCancelled ? 3 : phase & NSEventPhaseEnded ? 2 :
                  !precise ? 4 : !horizontalStarted && phase != NSEventPhaseNone ? 1 : 0;
        if (delta || key) {
            enqueue((Input){.kind=BM_HORIZONTAL, .x=(int64_t)floor(pos.x), .y=(int64_t)floor(pos.y),
                            .mods=modifiers(event), .key=key, .delta=delta},nil);
            horizontalStarted = YES;
        }
        return;
    }
    scrollRemainder -= dy * (precise ? 1 : 38);
    int delta = (int)scrollRemainder;
    scrollRemainder -= delta;
    if (delta) pointer_event(event, BM_WHEEL, delta);
}
- (void)flagsChanged:(NSEvent *)event {
    if (recordingKeys) enqueue((Input){.kind=BM_MODIFIERS, .mods=modifiers(event)}, nil);
    else [super flagsChanged:event];
}
- (BOOL)performKeyEquivalent:(NSEvent *)event {
    int k = logical_key(event);
    // App commands go through the same contextual map as non-menu keys.
    // Leave Hide, Minimize and Quit to AppKit outside the recorder.
    if ((event.modifierFlags & NSEventModifierFlagCommand) && k &&
        (recordingKeys || (k != 'h' && (k != 'm' || modifiers(event) != BM_CTRL) && k != 'q'))) {
        if (k == 'w' && event.isARepeat) return YES;
        handle_key(event);
        return YES;
    }
    return [super performKeyEquivalent:event];
}
- (void)keyDown:(NSEvent *)event {
    int k = logical_key(event);
    if (!recordingKeys && (self.hasMarkedText || (!(modifiers(event) & BM_CTRL) && (!k || !event.characters.length ||
        (k >= 32 && k < 127 && (modifiers(event) & BM_ALT)))))) {
        [self interpretKeyEvents:@[event]];
    } else {
        handle_key(event);
    }
}
- (void)insertText:(id)value replacementRange:(NSRange)range {
    (void)range;
    [self unmarkText];
    enqueue((Input){.kind=BM_TEXT}, plain(value));
}
- (void)setMarkedText:(id)value selectedRange:(NSRange)range replacementRange:(NSRange)replacement {
    (void)range; (void)replacement;
    self.marked = plain(value);
}
- (BOOL)hasMarkedText { return self.marked.length > 0; }
- (void)unmarkText { self.marked = nil; }
- (NSRange)markedRange { return self.hasMarkedText ? NSMakeRange(0, self.marked.length) : NSMakeRange(NSNotFound, 0); }
- (NSRange)selectedRange { return NSMakeRange(self.marked.length, 0); }
- (NSArray *)validAttributesForMarkedText { return @[]; }
- (NSAttributedString *)attributedSubstringForProposedRange:(NSRange)r actualRange:(NSRangePointer)actual {
    (void)r;
    if (actual) *actual = NSMakeRange(NSNotFound, 0);
    return nil;
}
- (NSRect)firstRectForCharacterRange:(NSRange)range actualRange:(NSRangePointer)actual {
    if (actual) *actual = range;
    return [window convertRectToScreen:[self convertRect:bm_insertion_rect() toView:nil]];
}
- (NSUInteger)characterIndexForPoint:(NSPoint)point { (void)point; return NSNotFound; }
- (void)doCommandBySelector:(SEL)selector {
    if (selector == @selector(cancelOperation:)) [self unmarkText];
    else if (NSApp.currentEvent.type == NSEventTypeKeyDown) handle_key(NSApp.currentEvent);
}
@end

// Notification Center can respond on a private queue and long after the
// visible rows have changed. Resolve only requests from this account session.
static NSString *const mailCategory = @"boltmail.inbox";
static NSString *const mailAction = @"boltmail.open";
static NSMutableDictionary<NSString *, NSNumber *> *mailTargets;
static bool timeSensitive;

static void mail_settings(UNUserNotificationCenter *center, NSDictionary *session) {
    [center getNotificationSettingsWithCompletionHandler:^(UNNotificationSettings *settings) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!mailTargets || session != mailTargets) return;
            if (@available(macOS 12.0, *)) timeSensitive = settings.timeSensitiveSetting == UNNotificationSettingEnabled;
            BOOL allowed = settings.authorizationStatus == UNAuthorizationStatusAuthorized ||
                settings.authorizationStatus == UNAuthorizationStatusProvisional;
            enqueue((Input){.kind=BM_MAIL_AUTH, .key=allowed}, nil);
            notify();
        });
    }];
}

static void forget_requests(UNUserNotificationCenter *center, NSArray<NSString *> *keys) {
    if (!keys.count) return;
    [center removePendingNotificationRequestsWithIdentifiers:keys];
    [center removeDeliveredNotificationsWithIdentifiers:keys];
}

int32_t bm_mail_enable(int32_t enable) {
    @autoreleasepool {
        if (!NSBundle.mainBundle.bundleIdentifier.length) return 0;
        UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
        if (!enable) {
            forget_requests(center, mailTargets.allKeys);
            mailTargets = nil;
            timeSensitive = false;
            return 1;
        }
        mailTargets = [NSMutableDictionary dictionary];
        NSDictionary *session = mailTargets;
        [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
            completionHandler:^(BOOL granted, NSError *error) {
                (void)granted; (void)error;
                mail_settings(center, session);
            }];
        return 1;
    }
}

static NSString *mail_text(SLICE(text)) {
    if (!text_len) return @"";
    return [[NSString alloc] initWithBytes:text length:text_len encoding:NSUTF8StringEncoding] ?: @"";
}

int32_t bm_mail_alert(int64_t token, SLICE(sender), SLICE(subject), SLICE(preview), int32_t priority) {
    @autoreleasepool {
        if (!mailTargets || token <= 0) return 0;
        UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
        UNMutableNotificationContent *content = [UNMutableNotificationContent new];
        content.title = mail_text(sender, sender_len);
        content.subtitle = mail_text(subject, subject_len);
        content.body = mail_text(preview, preview_len);
        if (!content.body.length) { content.body = content.subtitle; content.subtitle = @""; }
        content.categoryIdentifier = mailCategory;
        content.threadIdentifier = mailCategory;
        if (bm_sounds_enabled()) content.sound = [UNNotificationSound soundNamed:@"arrival.wav"];
        if (@available(macOS 12.0, *)) {
            content.relevanceScore = priority ? 1.0 : 0.8;
            content.interruptionLevel = priority == 2 && timeSensitive ?
                UNNotificationInterruptionLevelTimeSensitive : UNNotificationInterruptionLevelActive;
        }
        for (NSString *old in mailTargets.allKeys) {
            if (mailTargets[old].longLongValue > token - 64) continue;
            forget_requests(center, @[old]);
            [mailTargets removeObjectForKey:old];
        }
        NSString *key = NSUUID.UUID.UUIDString;
        mailTargets[key] = @(token);
        UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:key content:content trigger:nil];
        [center addNotificationRequest:request withCompletionHandler:^(NSError *error) {
            dispatch_async(dispatch_get_main_queue(), ^{
                // A logout or privacy change may have raced the delivery.
                if (!mailTargets[key]) { forget_requests(center, @[key]); return; }
                if (!error) return;
                [mailTargets removeObjectForKey:key];
                enqueue((Input){.kind=BM_MAIL_FAILED, .key=token}, nil);
                notify();
            });
        }];
        return 1;
    }
}

@implementation BMDelegate
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
    didReceiveNotificationResponse:(UNNotificationResponse *)response
    withCompletionHandler:(void (^)(void))completionHandler {
    NSString *key = response.notification.request.identifier;
    BOOL open = [response.actionIdentifier isEqualToString:UNNotificationDefaultActionIdentifier] ||
        [response.actionIdentifier isEqualToString:mailAction];
    dispatch_async(dispatch_get_main_queue(), ^{
        NSNumber *token = mailTargets[key];
        if (token) {
            [mailTargets removeObjectForKey:key];
            forget_requests(center, @[key]);
            if (open) { enqueue((Input){.kind=BM_MAIL_OPEN, .key=token.longLongValue}, nil); notify(); }
        }
        completionHandler();
    });
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center
    willPresentNotification:(UNNotification *)notification
    withCompletionHandler:(void (^)(UNNotificationPresentationOptions))completionHandler {
    (void)center; (void)notification;
    // Boltmail submits only background mail. A key-window change may
    // race this callback, before the system has displayed the banner.
    if (@available(macOS 11.0, *)) completionHandler(UNNotificationPresentationOptionBanner |
        UNNotificationPresentationOptionList | UNNotificationPresentationOptionSound);
    else completionHandler(UNNotificationPresentationOptionAlert | UNNotificationPresentationOptionSound);
}
- (BOOL)windowShouldClose:(NSWindow *)sender {
    (void)sender;
    enqueue((Input){.kind=BM_QUIT}, nil);
    return NO;
}
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender {
    (void)sender;
    enqueue((Input){.kind=BM_QUIT}, nil);
    return NSTerminateCancel;
}
- (BOOL)applicationShouldHandleReopen:(NSApplication *)sender hasVisibleWindows:(BOOL)visible {
    (void)sender; (void)visible;
    [window makeKeyAndOrderFront:nil];
    return YES;
}
- (void)windowWillStartLiveResize:(NSNotification *)n {
    if (n.object != window) return;
    liveResize.tracking = true;
    liveResize.last = (Input){0};
    NSSize size = window.frame.size;
    bm_resize_begin(&feedback, (int)size.width, (int)size.height);
}
- (void)windowDidResize:(NSNotification *)n {
    if (n.object != window) return;
    resize();
    if (feedback.live) {
        NSSize size = window.frame.size;
        if (bm_resize_step(&feedback, (int)size.width, (int)size.height, feedback_time()))
            play_feedback(NSHapticFeedbackPatternAlignment);
    }
}
- (void)windowDidEndLiveResize:(NSNotification *)n {
    if (n.object != window) return;
    liveResize.tracking = false;
    resize(); // One regular event commits hit targets, file drops and scrolling.
    if (bm_resize_end(&feedback, feedback_time())) play_feedback(NSHapticFeedbackPatternLevelChange);
}
- (void)windowDidEnterFullScreen:(NSNotification *)n { (void)n; resize(); }
- (void)windowDidExitFullScreen:(NSNotification *)n { (void)n; resize(); }
- (void)windowDidChangeScreen:(NSNotification *)n { (void)n; resize(); }
- (void)windowDidChangeBackingProperties:(NSNotification *)n { (void)n; resize(); }
- (void)windowDidBecomeKey:(NSNotification *)n {
    (void)n;
    [window makeFirstResponder:desktop];
    if (mailTargets) mail_settings(UNUserNotificationCenter.currentNotificationCenter, mailTargets);
    resize();
    enqueue((Input){.kind=BM_ACTIVATION, .key=1}, nil);
}
- (void)windowDidResignKey:(NSNotification *)n {
    (void)n;
    downEvent = nil;
    feedback.live = false;
    enqueue((Input){.kind=BM_ACTIVATION, .key=0}, nil);
}
- (void)appearanceChanged:(NSNotification *)n {
    (void)n;
    resize();
    enqueue((Input){.kind=BM_APPEARANCE}, nil);
    notify();
}
- (void)action:(NSMenuItem *)sender {
    enqueue((Input){.kind=BM_KEY, .key=sender.tag & 0xffff, .mods=sender.tag >> 16, .delta=1}, nil);
}
@end

static NSMenu *add_menu(NSMenu *bar, NSString *name) {
    NSMenuItem *entry = [[NSMenuItem alloc] initWithTitle:name action:NULL keyEquivalent:@""];
    [bar addItem:entry];
    NSMenu *menu = [[NSMenu alloc] initWithTitle:name];
    entry.submenu = menu;
    return menu;
}

static void add_action(NSMenu *menu, NSString *title, NSString *equivalent, int key, int mods) {
    NSMenuItem *item = [menu addItemWithTitle:title action:@selector(action:) keyEquivalent:equivalent];
    item.target = delegate;
    item.tag = key | (mods << 16);
    item.keyEquivalentModifierMask = (mods & BM_CTRL ? NSEventModifierFlagCommand : 0) |
                                     (mods & BM_SHIFT ? NSEventModifierFlagShift : 0);
}

// The menu tag remains the command's original identity. Mouse activation
// keeps working even when a shortcut was removed or moved to another action.
void bm_menu_binding(int64_t key, int64_t mods, int64_t next, int64_t flags) {
    @autoreleasepool {
        NSInteger tag = (NSInteger)(key | (mods << 16));
        unichar c = 0;
        // Never install a plain letter as a menu equivalent. It could
        // otherwise steal keystrokes while composing or entering a password.
        if (flags & BM_CTRL) {
            if ((next >= 32 && next < 127) || next == 13 || next == 9 || next == 8) c = (unichar)next;
            if (next == 127) c = NSDeleteFunctionKey;
            if (next >= BM_LEFT && next <= BM_PGDOWN) {
                const unichar special[] = {NSLeftArrowFunctionKey, NSRightArrowFunctionKey, NSUpArrowFunctionKey,
                    NSDownArrowFunctionKey, NSHomeFunctionKey, NSEndFunctionKey, NSPageUpFunctionKey, NSPageDownFunctionKey};
                c = special[next - BM_LEFT];
            }
        }
        if (next == BM_F1) c = NSF1FunctionKey;
        if (next > BM_MENU && next <= BM_MENU + 11) c = (unichar)(NSF2FunctionKey + next - BM_MENU - 1);
        for (NSMenuItem *root in NSApp.mainMenu.itemArray) {
            for (NSMenuItem *item in root.submenu.itemArray) {
                if (item.target != delegate || item.tag != tag) continue;
                item.keyEquivalent = c ? [NSString stringWithCharacters:&c length:1] : @"";
                item.keyEquivalentModifierMask = (flags & BM_CTRL ? NSEventModifierFlagCommand : 0) |
                    (flags & BM_SHIFT ? NSEventModifierFlagShift : 0) | (flags & BM_ALT ? NSEventModifierFlagOption : 0);
                return;
            }
        }
    }
}

static void install_menu(void) {
    NSMenu *bar = [[NSMenu alloc] initWithTitle:@"Boltmail"];
    NSMenu *app = add_menu(bar, @"Boltmail");
    [app addItemWithTitle:@"About Boltmail" action:@selector(orderFrontStandardAboutPanel:) keyEquivalent:@""];
    [app addItem:NSMenuItem.separatorItem];
    add_action(app, @"Settings…", @",", ',', BM_CTRL);
    [app addItem:NSMenuItem.separatorItem];
    [app addItemWithTitle:@"Hide Boltmail" action:@selector(hide:) keyEquivalent:@"h"];
    [app addItemWithTitle:@"Quit Boltmail" action:@selector(terminate:) keyEquivalent:@"q"];
    NSMenu *file = add_menu(bar, @"File");
    add_action(file, @"New", @"n", 'n', BM_CTRL);
    add_action(file, @"Save", @"s", 's', BM_CTRL);
    [file addItem:NSMenuItem.separatorItem];
    add_action(file, @"Close Tab", @"w", 'w', BM_CTRL);
    add_action(file, @"Close Window", @"w", 'w', BM_CTRL | BM_SHIFT);
    NSMenu *edit = add_menu(bar, @"Edit");
    add_action(edit, @"Undo", @"z", 'z', BM_CTRL);
    add_action(edit, @"Redo", @"z", 'z', BM_CTRL | BM_SHIFT);
    [edit addItem:NSMenuItem.separatorItem];
    add_action(edit, @"Cut", @"x", 'x', BM_CTRL);
    add_action(edit, @"Copy", @"c", 'c', BM_CTRL);
    add_action(edit, @"Paste", @"v", 'v', BM_CTRL);
    add_action(edit, @"Select All", @"a", 'a', BM_CTRL);
    add_action(edit, @"Find Mail", @"f", 'f', BM_CTRL);
    NSMenu *view = add_menu(bar, @"View");
    add_action(view, @"Inbox", @"1", '1', BM_CTRL);
    add_action(view, @"Calendar", @"2", '2', BM_CTRL);
    add_action(view, @"Review", @"3", '3', BM_CTRL);
    [view addItem:NSMenuItem.separatorItem];
    add_action(view, @"Toggle Sidebar", @"b", 'b', BM_CTRL);
    add_action(view, @"Refresh", @"r", 'r', BM_CTRL);
    NSMenu *win = add_menu(bar, @"Window");
    [win addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:) keyEquivalent:@"m"];
    [win addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
    NSApp.windowsMenu = win;
    NSMenu *help = add_menu(bar, @"Help");
    add_action(help, @"Keyboard Shortcuts", @"", BM_F1, 0);
    NSApp.mainMenu = bar;
}

int32_t bm_window(int64_t width, int64_t height) {
    @autoreleasepool {
        [NSApplication sharedApplication];
        feedback = (struct BMHaptics){.disabled = [NSUserDefaults.standardUserDefaults boolForKey:muteFeedback]};
        [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
        delegate = [[BMDelegate alloc] init];
        NSApp.delegate = delegate;
        if (NSBundle.mainBundle.bundleIdentifier.length) {
            UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
            center.delegate = delegate;
            UNNotificationAction *open = [UNNotificationAction actionWithIdentifier:mailAction title:@"Open"
                options:UNNotificationActionOptionForeground];
            UNNotificationCategory *mail = [UNNotificationCategory categoryWithIdentifier:mailCategory
                actions:@[open] intentIdentifiers:@[] options:UNNotificationCategoryOptionCustomDismissAction];
            [center setNotificationCategories:[NSSet setWithObject:mail]];
        }
        install_menu();
        [NSApp finishLaunching];
        NSRect screen = NSScreen.mainScreen.visibleFrame;
        CGFloat w = MAX(560, MIN(width, screen.size.width - 64));
        CGFloat h = MAX(420, MIN(height, screen.size.height - 70));
        NSRect r = NSMakeRect(0, 0, w, h);
        NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
            NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskFullSizeContentView;
        window = [[BMWindow alloc] initWithContentRect:r styleMask:style backing:NSBackingStoreBuffered defer:NO];
        if (!window) return 0;
        window.releasedWhenClosed = NO;
        window.delegate = delegate;
        window.title = @"Boltmail";
        window.titleVisibility = NSWindowTitleHidden;
        // Ask AppKit for a full-height control group. An untitled unified
        // toolbar gives the system buttons real, clickable geometry. Never
        // reparent the buttons or move them outside their titlebar bounds.
        NSToolbar *titlebar = [[NSToolbar alloc] initWithIdentifier:@"Boltmail.Titlebar"];
        titlebar.displayMode = NSToolbarDisplayModeIconOnly;
        titlebar.allowsUserCustomization = NO;
        window.toolbar = titlebar;
        window.toolbarStyle = NSWindowToolbarStyleUnified;
        window.titlebarSeparatorStyle = NSTitlebarSeparatorStyleNone;
        window.titlebarAppearsTransparent = YES;
        window.movableByWindowBackground = NO;
        window.opaque = NO;
        window.backgroundColor = NSColor.clearColor;
        window.hasShadow = YES;
        window.acceptsMouseMovedEvents = YES;
        window.contentMinSize = NSMakeSize(560, 420);
        window.collectionBehavior = NSWindowCollectionBehaviorFullScreenPrimary;
        desktop = [[BMDesktop alloc] initWithFrame:r];
        desktop.material = NSVisualEffectMaterialSidebar;
        desktop.blendingMode = NSVisualEffectBlendingModeBehindWindow;
        desktop.state = NSVisualEffectStateFollowsWindowActiveState;
        desktop.autoresizingMask = NSViewWidthSizable | NSViewHeightSizable;
        desktop.wantsLayer = YES;
        window.contentView = desktop;
        [desktop registerForDraggedTypes:@[NSPasteboardTypeFileURL]];
        bm_install_canvas(window, desktop);
        cursor = NSCursor.arrowCursor;
        [window center];
        [window setFrameAutosaveName:@"Boltmail.MainWindow"];
        [window makeKeyAndOrderFront:nil];
        [window layoutIfNeeded];
        [window makeFirstResponder:desktop];
        [NSApp activateIgnoringOtherApps:YES];
        [NSDistributedNotificationCenter.defaultCenter addObserver:delegate selector:@selector(appearanceChanged:)
            name:@"AppleInterfaceThemeChangedNotification" object:nil];
        [NSWorkspace.sharedWorkspace.notificationCenter addObserver:delegate selector:@selector(appearanceChanged:)
            name:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification object:nil];
        bm_set_waker(notify);
        resize();
        return 1;
    }
}

static void wait_for_input(Input *event, BUFFER(text), int64_t timeout) {
    @autoreleasepool {
        NSDate *limit = [NSDate dateWithTimeIntervalSinceNow:MAX(0,timeout)/1000.0];
        while (!length) {
            if (drop_event(event, text, text_len)) return;
            @autoreleasepool {
                NSEvent *e = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:limit inMode:NSDefaultRunLoopMode dequeue:YES];
                if (!e || (e.type == NSEventTypeApplicationDefined && e.subtype == wakeCode)) {
                    *event = (Input){.kind=e ? BM_WAKE : BM_TIMEOUT};
                    return;
                }
                [NSApp sendEvent:e];
                [NSApp updateWindows];
            }
        }
        *event = events[head];
        NSData *bytes = payload[head];
        if (bytes.length > text_len) { if (bm_sounds_enabled()) NSBeep(); event->length = 0; }
        else event->length = (int64_t)copy_out(text, text_len, bytes.bytes, bytes.length);
        payload[head] = nil;
        head = (head + 1) % CAP;
        length--;
    }
}

void bm_next(Input *event, BUFFER(text), int64_t timeout, uint64_t owner) {
    liveResize.owner = owner;
    @try {
        wait_for_input(event, text, text_len, timeout);
    } @finally {
        liveResize.owner = 0;
    }
}

int32_t bm_alert(int32_t deliver) {
    @autoreleasepool {
        if (!NSBundle.mainBundle.bundleIdentifier.length) return 0;
        UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
        if (!deliver) {
            [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound
                completionHandler:^(BOOL granted, NSError *error) { (void)granted; (void)error; }];
        } else {
            UNMutableNotificationContent *content = [UNMutableNotificationContent new];
            content.title = @"Calendar reminder";
            content.body = @"Open Boltmail for event details.";
            if (bm_sounds_enabled()) content.sound = [UNNotificationSound soundNamed:@"reminder.wav"];
            UNNotificationRequest *request = [UNNotificationRequest requestWithIdentifier:@"boltmail.calendar"
                content:content trigger:nil];
            [center addNotificationRequest:request withCompletionHandler:nil];
        }
        return 1;
    }
}

void bm_command(int64_t cmd) {
    @autoreleasepool {
        switch (cmd) {
            case BM_RECORD_START: case BM_RECORD_END: recordingKeys = cmd == BM_RECORD_START; break;
            case BM_MINIMIZE: [window miniaturize:nil]; break;
            case BM_MAXIMIZE: [window performZoom:nil]; break;
            case BM_DRAG:
                if (downEvent) [window performWindowDragWithEvent:downEvent];
                downEvent = nil;
                break;
            case BM_PASTE: {
                NSString *pasted = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
                if (pasted.length && [pasted lengthOfBytesUsingEncoding:NSUTF8StringEncoding] <= 65536)
                    enqueue((Input){.kind=BM_TEXT}, pasted);
                else if (bm_sounds_enabled()) NSBeep();
                break;
            }
            case BM_FOCUS:
                if (window.miniaturized) [window deminiaturize:nil];
                [window makeKeyAndOrderFront:nil];
                [window makeFirstResponder:desktop];
                [NSApp activateIgnoringOtherApps:YES];
                break;
            case BM_BEEP: if (bm_sounds_enabled()) NSBeep(); break;
        }
    }
}

int32_t bm_reduce_motion(void) {
    @autoreleasepool {
        return NSWorkspace.sharedWorkspace.accessibilityDisplayShouldReduceMotion;
    }
}

int32_t bm_dark(void) {
    @autoreleasepool {
        NSAppearanceName name = [NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:
            @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]];
        return [name isEqual:NSAppearanceNameDarkAqua];
    }
}

void bm_cursor(int64_t style) {
    @autoreleasepool {
        cursor = style == 1 ? NSCursor.pointingHandCursor : style == 2 ? NSCursor.IBeamCursor :
            style == 3 ? NSCursor.closedHandCursor : style == 4 ? NSCursor.resizeUpDownCursor :
            style == 5 ? NSCursor.resizeLeftRightCursor : NSCursor.arrowCursor;
        [cursor set];
    }
}

static NSInteger private_change = -1;

void bm_copy(SLICE(text)) {
    @autoreleasepool {
        private_change = -1;
        NSString *s = [[NSString alloc] initWithBytes:text length:text_len encoding:NSUTF8StringEncoding];
        if (!s) return;
        NSPasteboard *p = NSPasteboard.generalPasteboard;
        [p clearContents];
        [p setString:s forType:NSPasteboardTypeString];
    }
}

int32_t bm_private_copy(SLICE(text)) {
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:text length:text_len encoding:NSUTF8StringEncoding];
        if (!s) return 0;
        NSPasteboard *p = NSPasteboard.generalPasteboard;
        [p prepareForNewContentsWithOptions:NSPasteboardContentsCurrentHostOnly];
        [p setData:[NSData data] forType:@"org.nspasteboard.ConcealedType"];
        [p setData:[NSData data] forType:@"org.nspasteboard.TransientType"];
        if (![p setString:s forType:NSPasteboardTypeString]) return 0;
        private_change = p.changeCount;
        return 1;
    }
}

void bm_expire_copy(void) {
    @autoreleasepool {
        if (private_change < 0) return;
        NSPasteboard *p = NSPasteboard.generalPasteboard;
        if (private_change == p.changeCount) [p clearContents];
        private_change = -1;
    }
}

int32_t bm_open(SLICE(url)) {
    @autoreleasepool {
        NSString *s = [[NSString alloc] initWithBytes:url length:url_len encoding:NSUTF8StringEncoding];
        NSURL *link = s ? [NSURL URLWithString:s] : nil;
        return [link.scheme.lowercaseString isEqual:@"https"] && link.host.length && !link.user &&
               [NSWorkspace.sharedWorkspace openURL:link];
    }
}

size_t bm_choose(int32_t save, SLICE(name), BUFFER(output)) {
    @autoreleasepool {
        NSSavePanel *panel;
        if (save) {
            panel = NSSavePanel.savePanel;
            NSString *file = [[NSString alloc] initWithBytes:name length:name_len encoding:NSUTF8StringEncoding];
            panel.nameFieldStringValue = file.lastPathComponent ?: @"Attachment";
            panel.canCreateDirectories = YES;
        } else {
            NSOpenPanel *open = NSOpenPanel.openPanel;
            open.canChooseDirectories = NO;
            open.canChooseFiles = YES;
            open.allowsMultipleSelection = NO;
            panel = open;
        }
        if ([panel runModal] != NSModalResponseOK || !panel.URL.isFileURL) return 0;
        NSData *path = [panel.URL.path dataUsingEncoding:NSUTF8StringEncoding];
        return copy_out(output, output_len, path.bytes, path.length);
    }
}

void bm_close(void) {
    @autoreleasepool {
        if (mailTargets) bm_mail_enable(0);
        if (NSBundle.mainBundle.bundleIdentifier.length) UNUserNotificationCenter.currentNotificationCenter.delegate = nil;
        [desktop unregisterDraggedTypes];
        bm_drop_zone(0, 0, 0, 0, 0);
        bm_set_waker(NULL);
        [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:delegate];
        [NSDistributedNotificationCenter.defaultCenter removeObserver:delegate];
        window.delegate = nil;
        [window orderOut:nil];
        bm_release_canvas();
        [window close];
        NSApp.delegate = nil;
        desktop = nil;
        delegate = nil;
        window = nil;
        downEvent = nil;
    }
}

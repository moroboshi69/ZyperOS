//! The notification shown when copying or installing is complete (Settings,
//! General). macOS's own center, asked for in the app's name; the system's
//! through Tauri's plugin elsewhere. The page has the words.

/// Asks the player's leave, where the system wants it asked, before the
/// first notification
#[tauri::command]
pub fn notify_allow() {
    #[cfg(target_os = "macos")]
    mac::allow();
}

#[tauri::command]
pub fn notify_done(app: tauri::AppHandle, title: String, body: String) {
    #[cfg(target_os = "macos")]
    {
        let _ = app;
        mac::show(&title, &body);
    }
    #[cfg(not(target_os = "macos"))]
    {
        use tauri_plugin_notification::NotificationExt;
        if let Err(e) = app.notification().builder().title(title).body(body).show() {
            log_line!("notification: {e}");
        }
    }
}

#[cfg(target_os = "macos")]
mod mac {
    use block2::RcBlock;
    use objc2::runtime::Bool;
    use objc2_foundation::{NSBundle, NSError, NSString};
    use objc2_user_notifications::{UNAuthorizationOptions, UNMutableNotificationContent, UNNotificationRequest, UNUserNotificationCenter};

    /// None for a program run outside its .app (cargo run, the tests): the
    /// center belongs to a bundle, and asking for it without one ends the
    /// program
    fn center() -> Option<objc2::rc::Retained<UNUserNotificationCenter>> {
        NSBundle::mainBundle().bundleIdentifier()?;
        Some(UNUserNotificationCenter::currentNotificationCenter())
    }

    fn said(what: &str, e: *mut NSError) {
        // SAFETY: the center hands its block an error that lives through the call, or null
        if let Some(e) = unsafe { e.as_ref() } {
            log_line!("notification: {what}: {}", e.localizedDescription());
        }
    }

    pub fn allow() {
        let Some(c) = center() else { return };
        let done = RcBlock::new(|ok: Bool, e: *mut NSError| {
            said("asking", e);
            if !ok.as_bool() {
                log_line!("notification: not allowed in System Settings");
            }
        });
        c.requestAuthorizationWithOptions_completionHandler(UNAuthorizationOptions::Alert | UNAuthorizationOptions::Sound, &done);
    }

    pub fn show(title: &str, body: &str) {
        let Some(c) = center() else { return };
        let what = UNMutableNotificationContent::new();
        what.setTitle(&NSString::from_str(title));
        what.setBody(&NSString::from_str(body));
        let r = UNNotificationRequest::requestWithIdentifier_content_trigger(&NSString::from_str("done"), &what, None);
        let done = RcBlock::new(|e: *mut NSError| said("showing", e));
        c.addNotificationRequest_withCompletionHandler(&r, Some(&done));
    }
}

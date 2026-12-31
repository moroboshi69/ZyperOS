// The computer kept awake while the installer writes a card or a Flash Drive:
// the system's own keep-awake, taken as a job starts and given back as it
// ends, done, failed or cancelled. When the installer ends any other way
// (closed by force, crashed), the system gives it back by itself, as each
// ties it to the process that holds it.
//
// macOS: a power assertion against idle sleep, the one `caffeinate -i` takes
// (IOKit's IOPMAssertionCreateWithName, PreventUserIdleSystemSleep), given
// back with IOPMAssertionRelease, and by powerd as its process ends.
//
// Linux: a logind inhibitor lock against idle and sleep (systemd-inhibit
// --what=idle:sleep --mode=block). systemd-inhibit holds it while its
// command runs, and runs that command only once the lock is taken: here a
// line to say so, then cat of a pipe from the installer, which ends as the
// installer closes the pipe, or as the kernel does when the installer ends.
//
// Windows: the job thread's own execution state (SetThreadExecutionState with
// ES_CONTINUOUS and ES_SYSTEM_REQUIRED), given back with ES_CONTINUOUS alone,
// and by Windows as the thread ends. It belongs to the thread that asked, so
// an Awake never leaves its thread there.
//
// A computer that gives no keep-awake (no logind, a lock refused) writes as
// it always has. Closing the lid still does what the system's lid setting
// says: this holds off idle sleep. The screen may still go dark.

/// The keep-awake, held while a job runs; given back as it is dropped
#[cfg_attr(not(any(target_os = "macos", target_os = "linux", windows)), allow(dead_code))]
pub struct Awake {
    #[cfg(target_os = "macos")]
    id: u32,
    #[cfg(target_os = "linux")]
    lock: std::process::Child,
    /// Not Send: the thread that asked gives it back
    #[cfg(windows)]
    _thread: std::marker::PhantomData<*const ()>,
}

/// The names the system shows the keep-awake by
#[cfg_attr(not(any(target_os = "macos", target_os = "linux")), allow(dead_code))]
const WHO: &str = "ZyperOS Installer";
#[cfg_attr(not(any(target_os = "macos", target_os = "linux")), allow(dead_code))]
const WHY: &str = "Writing a card";

/// The system's keep-awake, held; None where the system gives none
pub fn hold() -> Option<Awake> {
    #[cfg(target_os = "macos")]
    return mac::hold();
    #[cfg(target_os = "linux")]
    return hold_with("systemd-inhibit");
    #[cfg(windows)]
    return win::hold();
    #[cfg(not(any(target_os = "macos", target_os = "linux", windows)))]
    return None;
}

impl Drop for Awake {
    fn drop(&mut self) {
        #[cfg(target_os = "macos")]
        mac::release(self.id);
        // cat ends as its pipe closes, and systemd-inhibit with it: given
        // back once it has ended
        #[cfg(target_os = "linux")]
        {
            drop(self.lock.stdin.take());
            let _ = self.lock.wait();
        }
        #[cfg(windows)]
        win::release();
    }
}

#[cfg(target_os = "macos")]
mod mac {
    use std::ffi::{c_char, c_void, CString};

    #[link(name = "CoreFoundation", kind = "framework")]
    extern "C" {
        fn CFStringCreateWithCString(alloc: *const c_void, s: *const c_char, encoding: u32) -> *const c_void;
        fn CFRelease(cf: *const c_void);
    }

    #[link(name = "IOKit", kind = "framework")]
    extern "C" {
        fn IOPMAssertionCreateWithName(kind: *const c_void, level: u32, name: *const c_void, id: *mut u32) -> i32;
        fn IOPMAssertionRelease(id: u32) -> i32;
    }

    /// kCFStringEncodingUTF8, kIOPMAssertionLevelOn and kIOReturnSuccess
    const UTF8: u32 = 0x0800_0100;
    const LEVEL_ON: u32 = 255;
    const SUCCESS: i32 = 0;

    /// A CFString of `s`, null if it couldn't be made
    fn cf(s: &str) -> *const c_void {
        let s = CString::new(s).expect("no NUL in the names");
        unsafe { CFStringCreateWithCString(std::ptr::null(), s.as_ptr(), UTF8) }
    }

    pub fn hold() -> Option<super::Awake> {
        let kind = cf("PreventUserIdleSystemSleep");
        let name = cf(&format!("{}: {}", super::WHO, super::WHY));
        let mut id = 0;
        let made = !kind.is_null()
            && !name.is_null()
            && unsafe { IOPMAssertionCreateWithName(kind, LEVEL_ON, name, &mut id) } == SUCCESS;
        for s in [kind, name] {
            if !s.is_null() {
                unsafe { CFRelease(s) };
            }
        }
        made.then_some(super::Awake { id })
    }

    pub fn release(id: u32) {
        unsafe { IOPMAssertionRelease(id) };
    }
}

#[cfg(windows)]
mod win {
    use windows::Win32::System::Power::{SetThreadExecutionState, ES_CONTINUOUS, ES_SYSTEM_REQUIRED};

    pub fn hold() -> Option<super::Awake> {
        // The state before this one, 0 when Windows refused
        let was = unsafe { SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED) };
        (was.0 != 0).then_some(super::Awake { _thread: std::marker::PhantomData })
    }

    pub fn release() {
        unsafe { SetThreadExecutionState(ES_CONTINUOUS) };
    }
}

/// systemd-inhibit's lock, through `tool`: held once its command has said
/// so, None if the tool isn't there or ended without the lock
#[cfg(target_os = "linux")]
fn hold_with(tool: &str) -> Option<Awake> {
    use std::io::BufRead;
    use std::process::{Command, Stdio};
    let mut lock = Command::new(tool)
        .args([
            "--what=idle:sleep",
            "--mode=block",
            "--no-ask-password",
            &format!("--who={WHO}"),
            &format!("--why={WHY}"),
            "sh",
            "-c",
            "echo held; exec cat >/dev/null",
        ])
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .ok()?;
    let mut line = String::new();
    let said = lock.stdout.take().map(std::io::BufReader::new).is_some_and(|mut out| out.read_line(&mut line).is_ok());
    // Dropped when not held: what the tool started, ended
    let awake = Awake { lock };
    (said && line == "held\n").then_some(awake)
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Whether the system lists this process's keep-awake: pmset on macOS
    #[cfg(target_os = "macos")]
    fn listed() -> bool {
        let out = std::process::Command::new("pmset").args(["-g", "assertions"]).output().unwrap();
        let mine = format!("pid {}(", std::process::id());
        let named = format!("PreventUserIdleSystemSleep named: \"{WHO}: {WHY}\"");
        String::from_utf8_lossy(&out.stdout).lines().any(|l| l.trim_start().starts_with(&mine) && l.contains(&named))
    }

    /// Held while a job runs, and given back as it ends, whatever its result,
    /// and as its thread panics
    #[cfg(target_os = "macos")]
    #[test]
    fn the_keep_awake_is_given_back() {
        assert!(!listed());
        let awake = hold();
        assert!(awake.is_some() && listed(), "held while the job runs");
        drop(awake);
        assert!(!listed(), "given back as the job ends");
        let panicked = std::thread::spawn(|| {
            let _awake = hold();
            assert!(listed());
            panic!("a job that panics");
        })
        .join();
        assert!(panicked.is_err());
        assert!(!listed(), "given back as its thread panics");
    }

    /// Windows: held on the thread that asked while the job runs, and given
    /// back as it ends, whatever its result, and as the job panics
    #[cfg(windows)]
    #[test]
    fn the_keep_awake_is_given_back() {
        use windows::Win32::System::Power::{SetThreadExecutionState, ES_CONTINUOUS, ES_SYSTEM_REQUIRED};
        // Setting a state answers with the one before it: read, and put back.
        // Held is both together: without ES_CONTINUOUS the other is no state,
        // only the idle timer set back once (Wine starts a process with it)
        const HELD: u32 = ES_CONTINUOUS.0 | ES_SYSTEM_REQUIRED.0;
        let held = || unsafe {
            let was = SetThreadExecutionState(ES_CONTINUOUS);
            let is = was.0 & HELD == HELD;
            if is {
                SetThreadExecutionState(was);
            }
            is
        };
        assert!(!held(), "nothing held before the job");
        let awake = hold();
        assert!(awake.is_some() && held(), "held while the job runs");
        drop(awake);
        assert!(!held(), "given back as the job ends");
        let panicked = std::panic::catch_unwind(|| {
            let _awake = hold();
            assert!(held());
            panic!("a job that panics");
        });
        assert!(panicked.is_err());
        assert!(!held(), "given back as the job panics");
    }

    /// Linux: the lock through a systemd-inhibit of the test's own, which
    /// takes no lock and runs its command as the real one does: held while
    /// its command runs, which ends as the job does, whatever its result, as
    /// its thread panics, and as the installer is killed; and nothing held
    /// where the tool refuses or isn't there
    #[cfg(target_os = "linux")]
    #[test]
    fn the_keep_awake_is_given_back() {
        use std::io::{BufRead, Read};
        use std::os::unix::fs::PermissionsExt;
        use std::path::Path;
        // The installer killed while it holds the lock: this test again, as
        // a child that holds it until the parent kills it
        if let Ok(tool) = std::env::var("ZYPEROS_AWAKE_TOOL") {
            let _awake = hold_with(&tool).expect("held");
            println!("holding");
            let _ = std::io::stdin().read(&mut [0]);
            return;
        }
        let dir = std::env::temp_dir().join(format!("zyperos-fake-inhibit-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let tool = dir.join("systemd-inhibit");
        let d = dir.display();
        std::fs::write(&tool, format!(
            "#!/bin/sh\necho \"$*\" >> '{d}/asked'\n[ -e '{d}/refuse' ] && exit 1\n\
             while [ \"${{1#--}}\" != \"$1\" ]; do shift; done\necho $$ > '{d}/pid'\n\
             [ -p '{d}/alive' ] && exec 3> '{d}/alive'\nexec \"$@\"\n"
        )).unwrap();
        std::fs::set_permissions(&tool, std::fs::Permissions::from_mode(0o755)).unwrap();
        let tool = tool.to_str().unwrap();
        let running = || {
            let pid = std::fs::read_to_string(dir.join("pid")).unwrap();
            Path::new(&format!("/proc/{}", pid.trim())).exists()
        };
        // Held, as the system's tool is asked
        let awake = hold_with(tool);
        assert!(awake.is_some() && running(), "held while the job runs");
        assert_eq!(
            std::fs::read_to_string(dir.join("asked")).unwrap(),
            "--what=idle:sleep --mode=block --no-ask-password --who=ZyperOS Installer --why=Writing a card \
             sh -c echo held; exec cat >/dev/null\n"
        );
        drop(awake);
        assert!(!running(), "given back as the job ends");
        // A job that panics
        let of_the_job = tool.to_string();
        let panicked = std::thread::spawn(move || {
            let _awake = hold_with(&of_the_job).expect("held");
            panic!("a job that panics");
        })
        .join();
        assert!(panicked.is_err());
        assert!(!running(), "given back as its thread panics");
        // The installer killed: the lock's command ends as the kernel closes
        // its pipe. The parent reads the fifo the tool's command holds open
        // till it ends: the read ends only then
        let fifo = dir.join("alive");
        assert!(std::process::Command::new("mkfifo").arg(&fifo).status().unwrap().success());
        let mut child = std::process::Command::new(std::env::current_exe().unwrap())
            .args(["--exact", "awake::tests::the_keep_awake_is_given_back", "--nocapture"])
            .env("ZYPEROS_AWAKE_TOOL", tool)
            .stdin(std::process::Stdio::piped())
            .stdout(std::process::Stdio::piped())
            .spawn()
            .unwrap();
        let mut alive = std::fs::File::open(&fifo).unwrap();
        // After the test harness's own lines
        let out = std::io::BufReader::new(child.stdout.take().unwrap());
        assert!(out.lines().map_while(Result::ok).any(|l| l == "holding"), "the child holds the lock");
        child.kill().unwrap();
        child.wait().unwrap();
        assert_eq!(alive.read(&mut [0; 8]).unwrap(), 0, "given back as the installer is killed");
        std::fs::remove_file(&fifo).unwrap();
        // Refused, or no tool: nothing held, and the job goes on
        std::fs::write(dir.join("refuse"), "").unwrap();
        assert!(hold_with(tool).is_none(), "refused");
        assert!(hold_with(&dir.join("none").to_string_lossy()).is_none(), "no tool");
        let _ = std::fs::remove_dir_all(&dir);
    }

    /// The job thread holds the keep-awake for the job, and gives it back
    /// as the job's result is in, before anything else (main.rs's start)
    #[test]
    fn the_jobs_are_kept_awake() {
        let main = include_str!("main.rs");
        let at = |s: &str| main.find(s).unwrap_or_else(|| panic!("main.rs has no {s:?}"));
        let (held, job, given, after) =
            (at("let awake = awake::hold();"), at("let result = std::panic::catch_unwind("), at("drop(awake);"), at("if ahead && result.is_err() {"));
        assert!(held < job && job < given && given < after);
        assert!(main[held..job].trim_start_matches("let awake = awake::hold();").trim().is_empty(), "held right before the job");
        assert!(main[job..given].trim_end().ends_with("applog::panic_text(&*p))));"), "given back right after the job, a panicked one too");
    }

    /// Run by hand where the system's keep-awake is to be seen (a Mac, a
    /// Linux computer with logind): held until stdin ends, so that a kill can
    /// be tried too
    #[test]
    #[ignore]
    fn awake_device() {
        use std::io::Read;
        let awake = hold();
        println!("awake held {} pid {}", awake.is_some(), std::process::id());
        let _ = std::io::stdin().read_to_end(&mut Vec::new());
        drop(awake);
        println!("awake given back");
    }
}

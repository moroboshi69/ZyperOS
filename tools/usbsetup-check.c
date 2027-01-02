/* SPDX-License-Identifier: GPL-3.0-only */
/* A USB gadget bound with no cable in, and the plug after it: see
 * tools/usbsetup-check.sh, which takes driver.h out of the kernel patch: the
 * PHY driver's state machine, its charger detection and its set_mode, and
 * dwc2's pullup, resume and change of role. This file plays what is under
 * them: a core whose soft reset ends only with the PHY's clock, and which
 * comes out of it with its registers wiped, and a host that starts 50 ms after
 * its setup, on a port that may have a 5 V of its own (the R36S's). Each case
 * is a process of its own, as the PHY driver keeps a static. */
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#define container_of(p, t, m) ((t *)((char *)(p) - offsetof(t, m)))
#define fallthrough __attribute__((__fallthrough__))
#define HZ 300
typedef unsigned int u32;
enum power_supply_type { POWER_SUPPLY_TYPE_UNKNOWN, POWER_SUPPLY_TYPE_USB, POWER_SUPPLY_TYPE_USB_DCP, POWER_SUPPLY_TYPE_USB_CDP };
enum { OTG_STATE_UNDEFINED, OTG_STATE_B_IDLE, OTG_STATE_B_PERIPHERAL, OTG_STATE_A_HOST };
enum { EXTCON_NONE, EXTCON_USB, EXTCON_USB_HOST, EXTCON_CHG_USB_SDP, EXTCON_CHG_USB_DCP, EXTCON_CHG_USB_CDP, NCABLE };
enum usb_dr_mode { USB_DR_MODE_UNKNOWN, USB_DR_MODE_HOST, USB_DR_MODE_PERIPHERAL, USB_DR_MODE_OTG };
enum phy_mode { PHY_MODE_INVALID, PHY_MODE_USB_HOST, PHY_MODE_USB_DEVICE, PHY_MODE_USB_OTG };
enum { USB2PHY_PORT_OTG, USB2PHY_PORT_HOST };
enum { USB_SPEED_UNKNOWN };
enum { DWC2_L0, DWC2_L2 };
#define GOTGCTL 0
#define GOTGCTL_CONID_B 1u

/* ---- what the PHY driver stands on ---- */
enum reg { R_BVALID, R_OPMODE, R_DP, R_CP, R_DCP, R_IDM, R_IDP, R_VDM, R_VDP, R_RDM };
struct usb2phy_reg { enum reg r; };
struct work_struct { int x; };
struct delayed_work { struct work_struct work; bool on; long at; };
struct mutex { int held; };
struct regmap { int x; };
struct device { void *drv; struct device *parent; };
struct phy { struct device dev; void *data; };
struct extcon_dev { int st[NCABLE], told; };
struct chg_regs { struct usb2phy_reg cp_det, dcp_det, dp_det, idm_sink_en, idp_sink_en, idp_src_en, rdm_pdwn_en, vdm_src_en, vdp_src_en, opmode; };
struct cfg { struct chg_regs chg_det; };
struct port_cfg { struct usb2phy_reg utmi_bvalid; };
#define OTG_SCHEDULE_DELAY	(2 * HZ)
#define CHG_DCD_POLL_TIME	(100 * HZ / 1000)
#define CHG_DCD_MAX_RETRIES	6
#define CHG_PRIMARY_DET_TIME	(40 * HZ / 1000)
#define CHG_SECONDARY_DET_TIME	(40 * HZ / 1000)
enum usb_chg_state { USB_CHG_STATE_UNDEFINED, USB_CHG_STATE_WAIT_FOR_DCD, USB_CHG_STATE_DCD_DONE, USB_CHG_STATE_PRIMARY_DONE, USB_CHG_STATE_SECONDARY_DONE, USB_CHG_STATE_DETECTED };
struct rockchip_usb2phy { struct regmap *grf; struct cfg *phy_cfg; struct extcon_dev *edev; enum usb_chg_state chg_state; enum power_supply_type chg_type; int dcd_retries; };
struct rockchip_usb2phy_port {
	struct phy *phy; struct port_cfg *port_cfg; bool suspended, held, vbus_attached; int state;
	struct delayed_work chg_work, otg_sm_work; struct mutex mutex; unsigned port_id; enum usb_dr_mode mode;
};

/* ---- what dwc2 stands on ---- */
struct usb_hcd { int x; };
struct usb_gadget { int speed; };
struct gdriver { struct { const char *name; } driver; };
struct flags { struct { bool port_connect_status, port_connect_status_change; } b; };
struct dwc2_hsotg {
	struct device *dev; struct usb_gadget gadget; struct gdriver *driver; struct phy *phy; struct work_struct wf_otg;
	enum usb_dr_mode dr_mode; int op_state, lx_state; bool enabled, bus_suspended, in_ppd; struct flags flags; int lock; struct mutex setup_lock;
};

static struct { bool vbus, dp, cp, dcp; } port;		/* the cable */
static struct { bool pending, up, irqs, offers, host, hung, asks; } core;	/* the controller's registers and the reset it waits for */
static long now;
static int offs, bad, atomic;
static bool refuse, unplug_in_setup;
static bool clocked = true, alone = true;	/* the PHY's clock runs; each setup had the lock */
static bool own_5v;				/* the host turns the port's power on */
static struct delayed_work hcd_start;
static struct rockchip_usb2phy rphy;
static struct rockchip_usb2phy_port rp;
static struct dwc2_hsotg hs;
static struct extcon_dev ed;
static void stop(const char *why) { printf("  FAIL %s\n", why); exit(1); }
static void is(const char *what, bool ok) { printf("  %s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad++; }

__attribute__((unused)) static void mutex_lock(struct mutex *m) { if (atomic) stop("a mutex under the spinlock"); if (m->held++) stop("a mutex taken twice"); }
__attribute__((unused)) static void mutex_unlock(struct mutex *m) { m->held--; }
#define spin_lock_irqsave(l, f) do { (f) = 0; (void)(f); ++*(l); atomic++; } while (0)
#define spin_unlock_irqrestore(l, f) do { (void)(f); --*(l); atomic--; } while (0)
static struct regmap *get_reg_base(struct rockchip_usb2phy *r) { return r->grf; }
static void *dev_get_drvdata(struct device *d) { return d->drv; }
__attribute__((unused)) static void *phy_get_drvdata(struct phy *p) { return p->data; }
static bool property_enabled(struct regmap *b, const struct usb2phy_reg *r)
{
	(void)b;
	return r->r == R_BVALID ? port.vbus : r->r == R_DP ? port.dp : r->r == R_CP ? port.cp : r->r == R_DCP ? port.dcp : false;
}
/* The charger detection's two modes, 5 and 1, both have the PHY's suspend bit at 0: suspended */
static int property_enable(struct regmap *b, const struct usb2phy_reg *r, bool en) { (void)b; (void)en; if (r->r == R_OPMODE) clocked = false; return 0; }
static int extcon_get_state(struct extcon_dev *e, unsigned c) { return e->st[c]; }
static int extcon_set_state_sync(struct extcon_dev *e, unsigned c, bool s) { e->st[c] = s; e->told++; return 0; }
__attribute__((unused)) static const char *usb_otg_state_string(int s) { (void)s; return ""; }
static void schedule_delayed_work(struct delayed_work *w, unsigned long d) { if (w->on) return; w->on = true; w->at = now + (long)d; }
#define dev_dbg(d, ...) ((void)(d), (void)sizeof(printf(__VA_ARGS__)))
#define dev_info dev_dbg
#define dev_err dev_dbg
__attribute__((unused)) static const char *chg_to_string(enum power_supply_type t) { (void)t; return ""; }
static void rockchip_chg_enable_dcd(struct rockchip_usb2phy *r, bool en) { (void)r; (void)en; }
static void rockchip_chg_enable_primary_det(struct rockchip_usb2phy *r, bool en) { (void)r; (void)en; }
static void rockchip_chg_enable_secondary_det(struct rockchip_usb2phy *r, bool en) { (void)r; (void)en; }
/* The PHY on: its clock runs, and a reset that waited for it ends now */
static int rockchip_usb2phy_power_on(struct phy *p)
{
	(void)p;
	if (refuse) return -EIO;
	if (!rp.suspended) return 0;
	rp.suspended = false;
	clocked = true;
	if (core.pending) core.pending = core.up = core.irqs = core.offers = core.host = false;
	return 0;
}
static int rockchip_usb2phy_power_off(struct phy *p) { (void)p; if (rp.suspended) return 0; if (port.vbus) offs++; rp.suspended = true; clocked = false; return 0; }

static int dwc2_core_reset(void)
{
	if (!hs.setup_lock.held) alone = false;
	core.up = core.irqs = core.offers = core.host = false;
	if (clocked) return 0;
	core.pending = core.hung = true;
	return -EBUSY;
}
static void rockchip_usb2phy_otg_sm_work(struct work_struct *work);
/* As the driver has them: the reset first, and nothing after one that hangs */
static void dwc2_hsotg_core_init_disconnected(struct dwc2_hsotg *h, bool usb_reset)
{
	(void)h; (void)usb_reset;
	if (!atomic) stop("the gadget's setup without the spinlock");
	if (dwc2_core_reset()) return;
	core.up = core.irqs = true;
}
static int dwc2_core_init(struct dwc2_hsotg *h, bool initial)
{
	int ret;

	(void)h; (void)initial;
	/* The cable's power goes just now, and the PHY's state machine sees it */
	if (unplug_in_setup) { port.vbus = false; rockchip_usb2phy_otg_sm_work(&rp.otg_sm_work.work); }
	ret = dwc2_core_reset();
	if (!ret) core.up = true;
	return ret;
}
static void dwc2_enable_global_interrupts(struct dwc2_hsotg *h) { (void)h; core.irqs = true; }
static void dwc2_hsotg_core_connect(struct dwc2_hsotg *h) { (void)h; core.offers = true; }
static void dwc2_hsotg_core_disconnect(struct dwc2_hsotg *h) { (void)h; core.offers = false; }
static void dwc2_hsotg_disconnect(struct dwc2_hsotg *h) { (void)h; }
static void dwc2_enable_acg(struct dwc2_hsotg *h) { (void)h; }
static void dwc2_hcd_start(struct dwc2_hsotg *h) { (void)h; schedule_delayed_work(&hcd_start, 50 * HZ / 1000); }
static void dwc2_vbus_supply_exit(struct dwc2_hsotg *h) { (void)h; }
static void dwc2_port_resume(struct dwc2_hsotg *h) { (void)h; }
static void dwc2_exit_partial_power_down(struct dwc2_hsotg *h, int a, bool b) { (void)h; (void)a; (void)b; }
static void dwc2_hcd_disconnect(struct dwc2_hsotg *h, bool f) { (void)h; (void)f; }
static void usb_hcd_poll_rh_status(struct usb_hcd *h) { (void)h; }
static struct usb_hcd *dwc2_hsotg_to_hcd(struct dwc2_hsotg *h) { static struct usb_hcd u; (void)h; return &u; }
static struct dwc2_hsotg *to_hsotg(struct usb_gadget *g) { return container_of(g, struct dwc2_hsotg, gadget); }
static bool role_host;
static u32 dwc2_readl(struct dwc2_hsotg *h, int r) { (void)h; (void)r; return role_host ? 0 : GOTGCTL_CONID_B; }
static bool dwc2_role_device(struct dwc2_hsotg *h, u32 gotgctl) { (void)h; return gotgctl & GOTGCTL_CONID_B; }
static bool dwc2_is_host_mode(struct dwc2_hsotg *h) { (void)h; return role_host; }
static bool dwc2_is_device_mode(struct dwc2_hsotg *h) { (void)h; return !role_host; }
static bool dwc2_is_device_enabled(struct dwc2_hsotg *h) { return h->enabled; }
static void msleep(int ms) { (void)ms; }
__attribute__((unused)) static int phy_set_mode(struct phy *p, enum phy_mode m);
#include "driver.h"
#ifdef NEW
static int phy_set_mode(struct phy *p, enum phy_mode m) { if (atomic) stop("the PHY under the spinlock"); return rockchip_usb2phy_set_mode(p, m, 0); }
#else
static int phy_set_mode(struct phy *p, enum phy_mode m) { (void)p; (void)m; return 0; }
#endif

/* The HCD's start: what it writes is lost without the PHY's clock, the port's power with it */
static void power_in(bool dp);
static void hcd_starts(void)
{
	if (!clocked || !core.up) return;
	core.host = true;
	if (own_5v && !port.vbus) power_in(true);
}
static struct cfg cfg = { { {R_CP}, {R_DCP}, {R_DP}, {R_IDM}, {R_IDP}, {R_IDP}, {R_RDM}, {R_VDM}, {R_VDP}, {R_OPMODE} } };
static struct port_cfg pc = { { R_BVALID } };
static struct regmap grf;
static struct device par, dev;
static struct phy phy;
static struct gdriver gd;
static void run(long ms)
{
	long end = now + ms * HZ / 1000;

	for (;;) {
		struct delayed_work *w = NULL;

		if (rp.chg_work.on && rp.chg_work.at <= end) w = &rp.chg_work;
		if (rp.otg_sm_work.on && rp.otg_sm_work.at <= end && (!w || rp.otg_sm_work.at < w->at)) w = &rp.otg_sm_work;
		if (hcd_start.on && hcd_start.at <= end && (!w || hcd_start.at < w->at)) w = &hcd_start;
		if (!w) break;
		w->on = false;
		if (w->at > now) now = w->at;
		if (w == &hcd_start) hcd_starts(); else if (w == &rp.chg_work) rockchip_chg_detect_work(&w->work); else rockchip_usb2phy_otg_sm_work(&w->work);
	}
	now = end;
}
/* The power comes: B-valid's interrupt runs the state machine at once. It goes: only the next look sees it */
static void power_in(bool dp) { port.vbus = true; port.dp = dp; port.cp = port.dcp = false; rockchip_usb2phy_otg_sm_work(&rp.otg_sm_work.work); }
static void power_out(void) { port.vbus = port.dp = false; }
static int bind(void) { return dwc2_hsotg_pullup(&hs.gadget, 1); }
/* The port's role: the forced mode raises an interrupt, if the core has its interrupts on */
static void role(bool host)
{
	role_host = host;
	if (core.irqs) { core.asks = true; dwc2_conn_id_status_change(&hs.wf_otg); run(100); }
}
/* The probe: the core is up, the PHY on, and usb_add_hcd() has put it in host mode */
static void start(bool vbus)
{
	par.drv = &rphy; phy.dev.parent = &par; phy.data = &rp;
	rphy = (struct rockchip_usb2phy){ &grf, &cfg, &ed, USB_CHG_STATE_UNDEFINED, POWER_SUPPLY_TYPE_UNKNOWN, 0 };
	rp = (struct rockchip_usb2phy_port){ .phy = &phy, .port_cfg = &pc, .state = OTG_STATE_UNDEFINED, .port_id = USB2PHY_PORT_OTG, .mode = USB_DR_MODE_OTG };
	hs = (struct dwc2_hsotg){ .dev = &dev, .phy = &phy, .driver = &gd, .dr_mode = USB_DR_MODE_OTG, .op_state = role_host ? OTG_STATE_A_HOST : OTG_STATE_B_PERIPHERAL };
	core.up = core.irqs = true;
	port.vbus = port.dp = vbus;
	schedule_delayed_work(&rp.otg_sm_work, OTG_SCHEDULE_DELAY * 3);
	phy_set_mode(&phy, PHY_MODE_USB_HOST);
#ifdef NEW
	dwc2_phy_hcd_added(&hs);
#endif
	if (role_host) dwc2_hcd_start(&hs);
}
int main(int argc, char **argv)
{
	int c = argc > 1 ? argv[1][0] - 'a' : -1, r;

	if (c < 0) {
		char cmd[600];
		int n = 0;

		for (int i = 0; i < 15; i++) { fflush(stdout); snprintf(cmd, sizeof cmd, "%s %c", argv[0], 'a' + i); if (system(cmd)) n++; }
		printf(n ? "usb setup: %d cases RED\n" : "usb setup: all green\n", n);
		return n ? 1 : 0;
	}
	switch (c) {
	case 0: puts("a gadget bound with no cable, then a dongle"); start(false); run(10000);
		is("no cable: the PHY is off", rp.suspended); r = bind();
		is("the bind is good, no reset hangs", !r && !core.hung && !core.pending); is("the gadget offers itself", core.offers);
		is("the PHY is off again after the bind", rp.suspended); run(60000); is("and stays off", rp.suspended);
		power_in(true); run(2000); is("the dongle's power: the PHY is on", !rp.suspended); role(true); is("the host starts", core.asks && core.host && core.up); break;
	case 1: puts("a gadget bound with no cable, then a computer"); start(false); run(10000); bind(); run(5000); power_in(true); run(2000);
		is("the PHY is on, and the computer meets the gadget", !rp.suspended && core.up && core.offers); is("SDP and USB are said", ed.st[EXTCON_CHG_USB_SDP] && ed.st[EXTCON_USB]); break;
	case 2: puts("a gadget bound again and again with no cable, then a dongle"); start(false); run(10000);
		for (int i = 0; i < 5; i++) { bind(); dwc2_hsotg_pullup(&hs.gadget, 0); run(700); }
		bind(); run(3000); power_in(true); run(2000); role(true); is("the host starts", core.host && core.up); break;
	case 3: puts("a gadget bound at the start, before the state machine's first look"); start(false); run(3500); bind(); run(10000);
		is("the PHY goes off at that look", rp.suspended); power_in(true); run(2000); role(true); is("the host starts", core.host && core.up); break;
	case 4: puts("a gadget bound while a computer's charger detection runs"); start(true); run(6100);
		is("the detection runs", rphy.chg_state != USB_CHG_STATE_UNDEFINED && rphy.chg_state != USB_CHG_STATE_DETECTED); bind(); run(5000);
		is("SDP and USB are said, once", ed.st[EXTCON_CHG_USB_SDP] && ed.st[EXTCON_USB] && ed.told == 2); is("the PHY never went off", !rp.suspended && !offs); is("the gadget offers itself", core.up && core.offers); break;
	case 5: puts("a gadget bound with a computer on the cable, the cable out and in"); start(true); run(12000); bind(); is("the PHY never went off", !rp.suspended && !offs);
		power_out(); run(5000); is("the cable out: the PHY is off", rp.suspended); power_in(true); run(2000); is("the computer meets the gadget again", !rp.suspended && core.up && core.offers); break;
	case 6: puts("the power goes while the port's role changes to device"); start(true); run(12000); role_host = true; rp.state = OTG_STATE_B_PERIPHERAL; unplug_in_setup = true; role(false); unplug_in_setup = false;
		is("no reset hangs", !core.hung); is("the PHY is off after it", rp.suspended); power_in(true); run(2000); role(true); is("the host starts at the next plug", core.host && core.up); break;
	case 7: puts("the port made a host with the PHY off"); start(false); run(10000); role(true); is("no reset hangs", !core.hung); power_in(true); run(2000); is("the host is there with the power", core.host && core.up && !rp.suspended); break;
	case 8: puts("a resume with a gadget and no cable"); start(false); run(10000); hs.enabled = true; r = dwc2_hsotg_resume(&hs); is("no reset hangs", !r && !core.hung);
		is("the PHY is off after it", rp.suspended); power_in(true); run(2000); role(true); is("the host starts", core.host && core.up); break;
	case 9: puts("a PHY that does not come on"); start(false); run(10000); refuse = true; r = bind(); is("the bind says so, and asks for no reset", r == -EIO && !core.hung && !core.pending); break;
	case 10: puts("a gadget let go with no cable"); start(false); run(10000); r = dwc2_hsotg_pullup(&hs.gadget, 0); is("nothing is reset, the PHY stays off", !r && !core.hung && rp.suspended && !hs.enabled); break;
	case 11: puts("a port with its own 5 V, a host from the start, a device for a computer, a host again"); own_5v = role_host = true; start(false); run(20000);
		is("a host from the start, with its 5 V", core.host && port.vbus && clocked); power_out(); role(false); run(5000); is("a device with no cable: the PHY is off", rp.suspended); role(true);
		is("the host starts and the port's own 5 V comes", core.host && port.vbus && clocked); run(10000); is("and stays", core.host && clocked && !core.hung); break;
	case 12: puts("the cable out in the charger detection, then a host"); start(true); run(6100); power_out(); role(true); run(5000);
		is("the detection is over", rphy.chg_state != USB_CHG_STATE_WAIT_FOR_DCD); is("the PHY stays on under the host", clocked && core.host); break;
	case 13: puts("a host with nothing on the port, then a device"); start(false); run(10000); role(true); run(60000); is("no reset hangs", !core.hung); role(false);
		is("the PHY is off after it", rp.suspended && !core.hung); power_in(true); run(2000); is("a computer finds the PHY on", clocked); break;
	case 14: puts("a gadget bound in a computer's charger detection, the cable out before its end"); start(true); run(6100); bind(); power_out(); run(300);
		is("the detection is over", ed.st[EXTCON_CHG_USB_SDP] || rphy.chg_state == USB_CHG_STATE_DETECTED || rphy.chg_state == USB_CHG_STATE_UNDEFINED); run(5000); power_in(true); run(2000); is("a computer finds the PHY on", clocked); break;
	}
#ifdef NEW
	if (!alone) is("one setup at a time: each had the lock", false);
	if (clocked == rp.suspended) is("the driver knows whether its PHY is on", false);
#endif
	return bad ? 1 : 0;
}

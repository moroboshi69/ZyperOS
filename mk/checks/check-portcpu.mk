CHECKS += check-portcpu
#| the CPU's settings after a port (`launch.sh`'s cpu_keep and cpu_back), over a folder that does
#| what Linux does, ondemand's settings gone with it and back as the kernel's own: after a port that
#| goes to performance and back, the image's `sampling_rate` and `up_threshold` are there again;
#| after one killed under performance, ondemand too; limits a port set; the highest clock is the CPU's own, not one
#| Linux had cut on a hot chip as the port started; nothing
#| written or said for a port that touched nothing, or with no cpufreq; the GPU's and the memory's
#| governor and limits (devfreq) the same way, after a port killed while it held both at their tops,
#| one that left the GPU held low, and one that wrote a limit the heat had cut; and run_port keeps
#| them before MP4's follower starts, which may hold the lowest clock up, and puts them back after it

check-portcpu:
	@sh tools/portcpu-check.sh

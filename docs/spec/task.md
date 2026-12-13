# L1 task/event (append after L0; full: LLM_SPEC.md)
event: event_loop(timers,watches,max_ms) // [{delay_ms,fn}][{handle,fn}]->{fired,ready,elapsed_ms}
task: run_tasks task_new task_run_slice task_yield task_sleep task_wait task_done task_cancel
 channel_send channel_recv_now run_watch(cycles,interval_ms,fn(cycle)->bool) // realtime
 work+heartbeat false stops value{tick,cycles}
task_debug: task_debug_new task_debug_step task_debug_run_until task_debug_trace task_debug_replay
idee: kit/exact/ui/zone

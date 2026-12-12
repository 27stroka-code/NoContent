"""Process-local peak resident memory for the offline authoring benchmark."""
import os


def peak_mib():
    if os.name != 'nt':
        import resource
        unit = 1024 if os.uname().sysname=='Darwin' else 1
        return round(resource.getrusage(resource.RUSAGE_SELF).ru_maxrss / (unit*1024),2)
    import ctypes as c
    from ctypes import wintypes as w

    class Counters(c.Structure):
        _fields_ = [('size',w.DWORD),('faults',w.DWORD)] + [
            (key,c.c_size_t) for key in ('peak','working','quota_peak_paged','quota_paged',
                                       'quota_peak_nonpaged','quota_nonpaged','pagefile','peak_pagefile')]

    kernel = c.WinDLL('kernel32', use_last_error=True)
    kernel.GetCurrentProcess.restype = w.HANDLE
    kernel.K32GetProcessMemoryInfo.argtypes = (w.HANDLE,c.POINTER(Counters),w.DWORD)
    kernel.K32GetProcessMemoryInfo.restype = w.BOOL
    stats = Counters()
    stats.size = c.sizeof(stats)
    if not kernel.K32GetProcessMemoryInfo(kernel.GetCurrentProcess(),c.byref(stats),stats.size):
        return None
    return round(stats.peak/(1024*1024),2)

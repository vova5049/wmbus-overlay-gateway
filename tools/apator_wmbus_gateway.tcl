# OpenOCD reader for the STM8 Wireless M-Bus gateway RAM interface, version 1.

# The STM8 keeps running: SWIM reads RAM on the fly. A halt/resume cycle per
# poll once restored a corrupt PC (0xFFFFFF) and sent the core into RAM
# (bench test), so the monitor never halts the core.
proc apator_gateway_read {address count} {
    return [read_memory $address 8 $count]
}

proc apator_gateway_snapshot {last {last_sig {}}} {
    set header [apator_gateway_read 0x0400 16]
    if {[llength $header] != 16 ||
        [format %02x%02x%02x%02x%02x {*}[lrange $header 0 4]] ne "4150475701"} {
        error "Nie znaleziono interfejsu RAM APGW v1. Sprawdź obraz firmware."
    }

    set entries {}
    set anchor $last
    set has_last 0
    set has_newer 0
    set sig_mismatch 0
    for {set slot 0} {$slot < 3} {incr slot} {
        set address [expr {0x0410 + 260 * $slot}]
        lassign [apator_gateway_read $address 5] valid hi lo rssi length
        if {$valid != 0xA5 || $length < 9} {
            continue
        }
        set seq [expr {($hi << 8) | $lo}]
        if {$anchor < 0} {
            # During the first poll, the live slots span at most three IDs.
            set anchor [expr {($seq - 3) & 0xFFFF}]
        }
        set delta [expr {($seq - $anchor) & 0xFFFF}]
        if {$delta == 0} {
            # Same sequence, other frame (RSSI + first 16 bytes with the access
            # number): the STM8 restarted and reused the sequence number.
            if {$last_sig eq {} || [apator_gateway_read [expr {$address + 3}] [llength $last_sig]] eq $last_sig} {
                set has_last 1
            } else {
                lassign [apator_gateway_read $address 3] valid2 hi2 lo2
                if {$valid2 != 0xA5 || $hi2 != $hi || $lo2 != $lo} {
                    # The firmware rewrote this slot during the read: a newer frame, not a restart.
                    set has_newer 1
                } else {
                    set sig_mismatch 1
                }
            }
        } elseif {$delta < 0x8000} {
            set has_newer 1
        }
        if {$delta == 0 || $delta >= 0x8000} {
            continue
        }
        set payload [apator_gateway_read [expr {$address + 4}] [expr {$length + 1}]]
        # The firmware clears valid before it rewrites a slot. Accept the copy
        # only if valid and the sequence number did not change while reading.
        lassign [apator_gateway_read $address 3] valid2 hi2 lo2
        if {$valid2 != 0xA5 || $hi2 != $hi || $lo2 != $lo} {
            continue
        }
        lappend entries [list $delta $seq $rssi $payload]
    }
    # The slot with the last emitted frame stays valid until a newer frame
    # replaces an older slot. Without it and without newer frames, the STM8
    # restarted (RAM cleared, sequence from 1). A 16-bit wrap keeps delta < 0x8000.
    set restarted [expr {$last >= 0 && ($sig_mismatch || (!$has_last && !$has_newer))}]
    if {$restarted} {
        # The caller reads again from the current frames.
        set entries {}
    }
    return [list $header [lsort -integer -index 0 $entries] $restarted]
}

proc apator_gateway_emit {raw_rssi bytes} {
    set timestamp [clock format [clock seconds] -gmt 1 -format {%Y-%m-%d %H:%M:%S}]
    set rssi [expr {$raw_rssi / 2 - 130}]
    set id [format %02x%02x%02x%02x {*}[lreverse [lrange $bytes 4 7]]]
    set hex [format [string repeat %02x [llength $bytes]] {*}$bytes]
    puts stdout "T1;1;1;$timestamp;$rssi;$rssi;$id;0x$hex"
    flush stdout
}

proc apator_gateway_monitor {{interval_ms 250} {duration_seconds 0}} {
    if {![string is integer -strict $interval_ms] || $interval_ms < 50} {
        error "Podaj interwał odczytu co najmniej 50 ms"
    }
    if {![string is integer -strict $duration_seconds] || $duration_seconds < 0} {
        error "Podaj czas nasłuchu w pełnych sekundach albo 0 dla pracy ciągłej"
    }
    init
    if {[[target current] curstate] ne "running"} {
        # A first SWIM session can find the STM8 stopped after the programmer reset.
        reset halt
        resume 0x8000
        sleep 100
    }
    # Reads on a running core log "target not halted" warnings; keep errors only.
    debug_level 0

    set last -1
    set last_sig {}
    set last_status -1
    set report_after 0
    set deadline [expr {[clock seconds] + $duration_seconds}]
    while {$duration_seconds == 0 || [clock seconds] < $deadline} {
        lassign [apator_gateway_snapshot $last $last_sig] header entries restarted
        if {$restarted} {
            echo "APGW: restart STM8 (sekwencja od nowa), odczyt od bieżących ramek"
            set last -1
            set last_sig {}
            lassign [apator_gateway_snapshot $last] header entries restarted
        }
        lassign [lrange $header 5 14] status part version syncs good invalid incomplete recoveries state detail
        set now [clock seconds]
        if {$status != $last_status || $now >= $report_after} {
            echo [format "APGW status=%02X SPIRIT1=%02X%02X state=%02X detail=%02X sync=%d good=%d invalid=%d incomplete=%d recovery=%d" \
                $status $part $version $state $detail $syncs $good $invalid $incomplete $recoveries]
            set last_status $status
            set report_after [expr {$now + 5}]
        }
        foreach entry $entries {
            lassign $entry delta seq rssi bytes
            if {$last >= 0 && (($seq - $last) & 0xFFFF) != 1} {
                echo "APGW: pominięto ramki między sekwencją $last a $seq"
            }
            apator_gateway_emit $rssi $bytes
            set last $seq
            set last_sig [concat $rssi [lrange $bytes 0 15]]
        }
        sleep $interval_ms
    }
}

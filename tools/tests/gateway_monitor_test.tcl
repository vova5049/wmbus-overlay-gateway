# Host test of apator_gateway_snapshot with a fake RAM (no OpenOCD, no hardware).
# Run: tclsh tools/tests/gateway_monitor_test.tcl
proc echo {m} {}
source [file join [file dirname [info script]] .. apator_wmbus_gateway.tcl]

# Byte-level fake RAM. Slot: valid, seq_hi, seq_lo, rssi, L, data...
proc setslots {slots} {
    set ::mem [dict create]
    set i 0
    foreach s $slots {
        lassign $s seq acc
        set a [expr {0x0410 + 260 * $i}]
        if {$seq < 0} {
            set bytes {0 0 0 0 20}
        } else {
            # L=20, C, M, M, ID x4, ver, type, CI, ACC (frame identity), ...
            set bytes [list 0xA5 [expr {$seq >> 8}] [expr {$seq & 255}] 100 20 0x44 0x01 0x06 1 2 3 4 5 7 0x7A $acc]
        }
        foreach b $bytes { dict set ::mem $a $b; incr a }
        incr i
    }
}
set ::hook {}
proc apator_gateway_read {address count} {
    if {$::hook ne {} && $address == [lindex $::hook 0]} {
        # Simulate the firmware rewriting a slot right after this read.
        set h [lindex $::hook 1]
        set ::hook {}
        set out [apator_gateway_read $address $count]
        setslots $h
        return $out
    }
    if {$address == 0x0400} { return {0x41 0x50 0x47 0x57 0x01 2 1 0x30 0 0 0 0 0 0x33 0 0} }
    set out {}
    for {set k 0} {$k < $count} {incr k} {
        lappend out [expr {[dict exists $::mem [expr {$address + $k}]] ? [dict get $::mem [expr {$address + $k}]] : 0}]
    }
    return $out
}
# Signature of an emitted frame, as the monitor keeps it.
proc sig {seq acc} {
    setslots [list [list $seq $acc]]
    return [apator_gateway_read 0x0413 17]
}
set failed 0
proc check {name last last_sig slots want_emit want_restart} {
    setslots $slots
    lassign [apator_gateway_snapshot $last $last_sig] header entries restarted
    set emit [lmap e $entries {lindex $e 1}]
    if {$emit ne $want_emit || $restarted != $want_restart} {
        puts "FAIL $name: emit={$emit} restarted=$restarted, want {$want_emit} $want_restart"
        incr ::failed
    }
}
check "no change" 102 [sig 102 9] {{100 7} {101 8} {102 9}} {} 0
check "new frame" 102 [sig 102 9] {{103 10} {101 8} {102 9}} {103} 0
check "restart, last 4, first 1" 4 [sig 4 9] {{1 50} {-1} {-1}} {} 1
check "restart, slots empty" 4 [sig 4 9] {{-1} {-1} {-1}} {} 1
check "restart, same sequence reused" 2 [sig 2 9] {{1 50} {2 51} {-1}} {} 1
check "restart, reused sequence and a newer one" 2 [sig 2 9] {{1 50} {2 51} {3 52}} {} 1
check "restart, last 40000: frame kept" 40000 [sig 40000 9] {{1 50} {-1} {-1}} {1} 0
check "16-bit wrap" 65535 [sig 65535 9] {{0 10} {65534 8} {65535 9}} {0} 0
check "16-bit wrap, two frames" 65535 [sig 65535 9] {{0 10} {1 11} {65535 9}} {0 1} 0
check "first poll after restart" -1 {} {{1 50} {2 51} {-1}} {1 2} 0
# Slot of frame 3 rewritten with frame 6 while its signature is read (frames 4-6 arrived).
setslots {{3 9} {4 10} {5 11}}
dict set ::mem 0x0416 99
set ::hook [list 0x0413 {{6 12} {4 10} {5 11}}]
lassign [apator_gateway_snapshot 3 [concat 100 20 0x44 0x01 0x06 1 2 3 4 5 7 0x7A 9 0 0 0 0]] h e r
if {$r != 0} { puts "FAIL slot rewrite during signature read: restarted=$r"; incr failed }
# The rewritten slot is the only sign of a newer frame (other slots empty).
setslots {{3 9} {-1} {-1}}
dict set ::mem 0x0416 99
set ::hook [list 0x0413 {{4 12} {-1} {-1}}]
lassign [apator_gateway_snapshot 3 [concat 100 20 0x44 0x01 0x06 1 2 3 4 5 7 0x7A 9 0 0 0 0]] h e r
if {$r != 0} { puts "FAIL only rewritten slot shows a newer frame: restarted=$r"; incr failed }
if {$failed} { exit 1 }
puts "PASS apator_gateway_snapshot"

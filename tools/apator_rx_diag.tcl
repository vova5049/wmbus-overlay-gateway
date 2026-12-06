# Read RX tuning counters of the gateway firmware (struct gateway_diag at 0x0720).
proc apator_diag_u16 {bytes index} {
    return [expr {([lindex $bytes $index] << 8) | [lindex $bytes [expr {$index + 1}]]}]
}
proc apator_rx_diag {} {
    set b [read_memory 0x0720 8 54]
    if {[lindex $b 0] != 0x44 || [lindex $b 1] != 0x47} { error "Brak struktury DG pod 0x0720" }
    set names {syncs len_bad crc_bad timeout overflow discarded ready_end good}
    set out {}
    for {set i 0} {$i < 8} {incr i} {
        lappend out "[lindex $names $i]=[apator_diag_u16 $b [expr {2 + 2 * $i}]]"
    }
    set sh {}; set gh {}
    for {set i 0} {$i < 8} {incr i} {
        lappend sh [apator_diag_u16 $b [expr {18 + 2 * $i}]]
        lappend gh [apator_diag_u16 $b [expr {34 + 2 * $i}]]
    }
    return "[join $out { }] max_fifo=[lindex $b 50] early=[apator_diag_u16 $b 52] sync_rssi(-116..2dB)=[join $sh ,] good_rssi=[join $gh ,]"
}
proc apator_rx_diag_watch {seconds {interval 30}} {
    init
    debug_level 0
    set end [expr {[clock seconds] + $seconds}]
    while {[clock seconds] < $end} {
        echo "[clock format [clock seconds] -format %T] [apator_rx_diag]"
        sleep [expr {$interval * 1000}]
    }
    echo "[clock format [clock seconds] -format %T] [apator_rx_diag]"
}

# Tuning block (struct gateway_tune at 0x0760): T N apply qi chflt rssi_th early_crc reserved.
proc apator_rx_tune_show {} {
    set t [read_memory 0x0760 8 8]
    if {[lindex $t 0] != 0x54 || [lindex $t 1] != 0x4E} { error "Brak struktury TN pod 0x0760" }
    return [format "qi=0x%02X chflt=0x%02X rssi_th=0x%02X early_crc=%d" \
        [lindex $t 3] [lindex $t 4] [lindex $t 5] [lindex $t 6]]
}
# Write the values, then apply = 0xA5. The firmware zeroes diag and starts the radio again.
proc apator_rx_tune {qi chflt rssi_th early_crc} {
    write_memory 0x0763 8 [list $qi $chflt $rssi_th $early_crc]
    write_memory 0x0762 8 {0xA5}
    sleep 300
    set a [read_memory 0x0762 8 1]
    if {$a != 0} { error "Firmware nie przyjął nastaw (apply=$a)" }
    return [apator_rx_tune_show]
}
# One measurement point: set, wait, print counters with a label.
proc apator_rx_point {label qi chflt rssi_th early_crc seconds} {
    echo "== $label [apator_rx_tune $qi $chflt $rssi_th $early_crc]"
    sleep [expr {$seconds * 1000}]
    echo "[clock format [clock seconds] -format %T] $label [apator_rx_diag]"
}

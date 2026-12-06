# Bench check for the overlay PCB. Only PB4/PB5/PB6 drive the SPI bus.
# PB7 remains an input. Send register-read frames only.
proc apator_spi_byte {pins tx} {
    set rx 0
    for {set bit 7} {$bit >= 0} {incr bit -1} {
        set data [expr {$pins | ((($tx >> $bit) & 1) << 6)}]
        write_memory 0x5005 8 [list $data]
        write_memory 0x5005 8 [list [expr {$data | 0x20}]]
        set idr [lindex [read_memory 0x5006 8 1] 0]
        if {($idr & 0x70) != (($data | 0x20) & 0x70)} {
            error "Unexpected CSn, SCLK or MOSI level at Port B"
        }
        set rx [expr {($rx << 1) | (($idr >> 7) & 1)}]
        write_memory 0x5005 8 [list $data]
    }
    return $rx
}

proc apator_spi_id_frame {pins address count selected} {
    set cs [expr {$pins | 0x10}]
    set frame [expr {$selected ? $pins : $cs}]
    write_memory 0x5005 8 [list $frame]
    sleep 1
    set reply {}
    foreach byte [concat [list 0x01 $address] [lrepeat $count 0x00]] {
        lappend reply [apator_spi_byte $frame $byte]
    }
    write_memory 0x5005 8 [list $cs]
    echo [format "CSn selected=%d, register=0x%02X, MISO=%s" $selected $address \
        [join [lmap byte $reply {format %02X $byte}] { }]]
    return [lrange $reply 2 end]
}

proc apator_check_spi_id {{sdn_mode keep}} {
    if {$sdn_mode ni {keep low cycle}} {
        error "Expected SDN mode: keep, low or cycle"
    }
    init
    halt 1500
    set state [read_memory 0x5005 8 5]
    lassign $state odr idr ddr cr1 cr2
    if {$ddr != 0 || ($cr2 & 0xF0) != 0} {
        resume
        error "Expected Port B in the smoke firmware input configuration"
    }
    if {$sdn_mode ne "keep"} {
        lassign [read_memory 0x500F 8 5] pd_odr pd_idr pd_ddr pd_cr1 pd_cr2
        if {($pd_ddr | $pd_cr2) & 0x80} {
            resume
            error "Expected PD7 in input mode without interrupts before the SDN cycle"
        }
    }

    set pins [expr {$odr & ~0x70}]
    set failed [catch {
        write_memory 0x5005 8 [list [expr {$pins | 0x10}]]
        # Enable the MISO input pull-up to distinguish high impedance from low.
        write_memory 0x5008 8 [list [expr {$cr1 | 0xF0}]]
        write_memory 0x5007 8 {0x70}
        set active [read_memory 0x5005 8 5]
        echo [format "PB with CSn high: ODR=%02X IDR=%02X DDR=%02X CR1=%02X CR2=%02X" {*}$active]

        if {$sdn_mode ne "keep"} {
            # Operator verified U1.36 PD7 to U2.15 SDN on the test board.
            set start [expr {$sdn_mode eq "cycle" ? $pd_odr | 0x80 : $pd_odr & ~0x80}]
            write_memory 0x500F 8 [list $start]
            write_memory 0x5012 8 [list [expr {$pd_cr1 | 0x80}]]
            write_memory 0x5011 8 [list [expr {$pd_ddr | 0x80}]]
            if {$sdn_mode eq "cycle"} {
                sleep 5
                set high [expr {([lindex [read_memory 0x5010 8 1] 0] >> 7) & 1}]
                if {$high != 1} {
                    error "PD7 did not reach a high level during the SDN cycle"
                }
                write_memory 0x500F 8 [list [expr {$pd_odr & ~0x80}]]
            }
            sleep 20
            set low [expr {([lindex [read_memory 0x5010 8 1] 0] >> 7) & 1}]
            echo "SDN mode $sdn_mode at U1 PD7, final level: $low"
            if {$low != 0} {
                error "PD7 did not reach a low level before SPI"
            }
        }

        set idle [apator_spi_id_frame $pins 0xF0 2 0]
        set id [apator_spi_id_frame $pins 0xF0 2 1]
        set version [apator_spi_id_frame $pins 0xF1 1 1]
        set repeat [apator_spi_id_frame $pins 0xF0 2 1]
        if {$id ne {1 48} || $version ne {48} || $id ne $repeat || $id eq $idle} {
            error "SPIRIT1 ID check failed"
        }
    } reason]
    if {$sdn_mode ne "keep"} {
        # Restore CR1 while PD7 is still an output to avoid a weak pull-up pulse.
        write_memory 0x5012 8 [list $pd_cr1]
        write_memory 0x5011 8 [list $pd_ddr]
        write_memory 0x500F 8 [list $pd_odr]
    }
    write_memory 0x5007 8 [list $ddr]
    write_memory 0x5008 8 [list $cr1]
    write_memory 0x5005 8 [list $odr]
    resume
    if {$failed} {
        error $reason
    }
    echo "PASS: SPIRIT1 DEVICE_INFO 01 30 via PB4-PB7"
}

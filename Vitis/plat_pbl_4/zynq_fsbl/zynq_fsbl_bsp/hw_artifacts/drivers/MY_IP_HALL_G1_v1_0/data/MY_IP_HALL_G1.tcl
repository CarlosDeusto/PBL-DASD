

proc generate {drv_handle} {
	xdefine_include_file $drv_handle "xparameters.h" "MY_IP_HALL_G1" "NUM_INSTANCES" "DEVICE_ID"  "C_S00_AXI_BASEADDR" "C_S00_AXI_HIGHADDR"
}

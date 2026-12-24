# Prove del nucleo del firmware V3 sul PC (serve solo g++ con C++17). I vettori vengono dal riferimento Python (tools/gen_vettori_firmware.py).
CXX ?= g++
test: build/test_conformance build/test_frames build/test_limits build/test_protocol build/test_medium build/test_live build/test_boost build/test_clock build/test_pps build/test_mesh build/test_rxgruppo build/test_slot build/test_pingpong_setup build/test_voice_msg build/test_testo_station build/test_testo build/test_msg build/test_msg_engine build/test_msg_station build/test_pingpong_station build/test_beacon_time build/test_pingpong_clock build/test_pingpong_world build/test_pingpong build/test_gruppo build/test_gruppotx build/test_freq build/test_display build/test_position build/test_nmea build/test_gps_probe build/test_geo build/test_testlog build/test_send_phase build/test_menu build/test_menu_v3 build/test_voice_direct build/test_voice_std build/test_voice_repeater build/test_node_window build/test_voce_r10 build/test_node_rest build/test_rest_sim build/test_mobile_wake build/test_pos_beacon build/test_pos_uplink build/test_position_text build/test_loop_stat build/test_photo_trim build/test_abort_mittente build/test_node_responder build/test_node_store build/test_node_shell build/test_node_selftest build/test_node_v2text build/test_node_data build/test_msg_relay build/test_node_list build/test_nodi_msg build/test_node_radio build/test_node_display build/test_node_sysop build/test_data_request build/test_nodo_web build/test_wifi_retry build/test_rx_quality build/test_ota build/test_ota_fetch build/test_data_dialog build/test_ack_perso
	./build/test_conformance tests/vettori
	./build/test_frames tests/vettori
	./build/test_limits tests/vettori
	python3 ../../tools/gen_tracce_protocollo.py build/tracce > /dev/null
	./build/test_protocol build/tracce
	python3 ../../tools/gen_riferimento_medio.py build/riferimento_medio.txt > /dev/null
	./build/test_medium build/riferimento_medio.txt
	./build/test_live
	./build/test_boost
	./build/test_clock
	./build/test_pps
	./build/test_mesh tests/vettori
	./build/test_rxgruppo tests/vettori
	./build/test_slot
	./build/test_pingpong_setup
	./build/test_voice_msg tests/vettori
	./build/test_testo_station
	./build/test_testo tests/vettori
	./build/test_msg tests/vettori
	./build/test_msg_engine
	./build/test_msg_station
	./build/test_pingpong_station
	./build/test_beacon_time tests/vettori
	./build/test_pingpong_clock
	./build/test_pingpong_world
	./build/test_pingpong tests/vettori
	./build/test_gruppo
	./build/test_gruppotx tests/vettori
	./build/test_freq
	./build/test_display
	./build/test_position
	./build/test_nmea
	./build/test_gps_probe
	./build/test_geo
	./build/test_testlog
	./build/test_send_phase
	./build/test_menu
	./build/test_menu_v3
	./build/test_voice_direct tests/vettori
	./build/test_voice_std tests/vettori
	./build/test_voice_repeater
	./build/test_node_window
	./build/test_voce_r10
	./build/test_node_rest
	./build/test_rest_sim
	./build/test_mobile_wake
	./build/test_pos_beacon
	./build/test_pos_uplink
	./build/test_position_text
	./build/test_loop_stat
	./build/test_photo_trim
	./build/test_abort_mittente
	./build/test_node_responder
	./build/test_node_store
	./build/test_node_shell
	./build/test_node_selftest
	./build/test_node_v2text
	./build/test_node_data
	./build/test_msg_relay
	./build/test_node_list
	./build/test_nodi_msg
	./build/test_node_radio
	./build/test_node_display
	./build/test_node_sysop
	./build/test_nodo_web
	./build/test_wifi_retry
	./build/test_rx_quality
	./build/test_ota tests/vettori
	./build/test_ota_fetch
	./build/test_data_dialog
	./build/test_data_request
	./build/test_ack_perso
	$(MAKE) -s oled-real
build/test_medium: tests/test_medium.cpp tests/sim_world.h src/medium.h src/img_proto.h src/frames.h src/chip_limits.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_medium.cpp
build/test_live: tests/test_live.cpp tests/sim_world.h src/live_bridge.h src/ble_bridge.h src/medium.h src/img_proto.h src/frames.h src/chip_limits.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_live.cpp
build/test_clock: tests/test_clock.cpp src/clock.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_clock.cpp
build/test_rxgruppo: tests/test_rxgruppo.cpp src/img_proto.h src/frames.h src/mesh_group.h src/estimate.h src/chip_limits.h tests/vettori/rxgruppo.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_rxgruppo.cpp
build/test_slot: tests/test_slot.cpp src/medium.h src/img_proto.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_slot.cpp
build/test_gruppotx: tests/test_gruppotx.cpp src/group_tx.h src/estimate.h tests/vettori/gruppotx.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_gruppotx.cpp
build/test_gruppo: tests/test_gruppo.cpp tests/sim_world_n.h tests/sim_world.h src/medium.h src/img_proto.h src/group_tx.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_gruppo.cpp
build/test_pingpong: tests/test_pingpong.cpp src/pingpong.h tests/vettori/pingpong.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pingpong.cpp
build/test_pingpong_world: tests/test_pingpong_world.cpp tests/sim_world.h src/pingpong.h src/img_proto.h src/mesh_group.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pingpong_world.cpp
build/test_pingpong_clock: tests/test_pingpong_clock.cpp tests/sim_world.h src/pp_engine.h src/pingpong.h src/img_proto.h src/mesh_group.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pingpong_clock.cpp
build/test_beacon_time: tests/test_beacon_time.cpp src/beacon_time.h src/clock.h src/mesh_group.h tests/vettori/beacon.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_beacon_time.cpp
build/test_pingpong_station: tests/test_pingpong_station.cpp tests/sim_world_n.h tests/sim_world.h src/medium.h src/pp_engine.h src/pingpong.h src/clock.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pingpong_station.cpp
build/test_testo: tests/test_testo.cpp src/texts.h src/mesh_group.h tests/vettori/testoframe.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_testo.cpp
build/test_msg: tests/test_msg.cpp src/mesh_group.h tests/vettori/msgframe.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_msg.cpp
build/test_msg_engine: tests/test_msg_engine.cpp src/msg_engine.h src/mesh_group.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_msg_engine.cpp
build/test_msg_station: tests/test_msg_station.cpp tests/sim_world_n.h tests/sim_world.h src/medium.h src/msg_engine.h src/texts.h src/beacon_time.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_msg_station.cpp
build/test_testo_station: tests/test_testo_station.cpp tests/sim_world_n.h tests/sim_world.h src/medium.h src/texts.h src/beacon_time.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_testo_station.cpp
build/test_voice_msg: tests/test_voice_msg.cpp src/voice_msg.h src/mesh_group.h tests/vettori/voce.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_voice_msg.cpp
build/test_pingpong_setup: tests/test_pingpong_setup.cpp tests/sim_world_n.h tests/sim_world.h src/medium.h src/pp_engine.h src/img_proto.h src/frames.h src/mesh_group.h src/clock.h src/texts.h src/beacon_time.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pingpong_setup.cpp
build/test_mesh: tests/test_mesh.cpp src/mesh_group.h src/estimate.h tests/vettori/mesh.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_mesh.cpp
build/test_pps: tests/test_pps.cpp src/pps.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_pps.cpp
build/test_boost: tests/test_boost.cpp src/boost.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_boost.cpp
build/test_freq: tests/test_freq.cpp tests/sim_world.h src/freq.h src/chip_limits.h src/medium.h src/img_proto.h src/frames.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_freq.cpp
build/test_display: tests/test_display.cpp src/display_model.h src/battery_info.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_display.cpp
build/test_position: tests/test_position.cpp src/position.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_position.cpp
build/test_gps_probe: tests/test_gps_probe.cpp src/gps_probe.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_gps_probe.cpp

build/test_nmea: tests/test_nmea.cpp src/nmea.h src/position.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_nmea.cpp
build/test_geo: tests/test_geo.cpp src/position.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_geo.cpp
build/test_testlog: tests/test_testlog.cpp src/testlog.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_testlog.cpp
build/test_send_phase: tests/test_send_phase.cpp src/send_phase.h src/img_proto.h src/medium.h tests/sim_world.h tests/testing.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_send_phase.cpp
build/test_ack_perso: tests/test_ack_perso.cpp tests/sim_world.h src/medium.h src/img_proto.h src/frames.h src/chip_limits.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_ack_perso.cpp
build/test_data_request: tests/test_data_request.cpp src/data_request.h tests/testing.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_data_request.cpp


build/test_menu: tests/test_menu.cpp src/menu.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_menu.cpp
build/test_menu_v3: tests/test_menu_v3.cpp src/menu_v3.h src/menu.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_menu_v3.cpp
build/test_voice_direct: tests/test_voice_direct.cpp src/voice_direct.h src/mesh_group.h src/estimate.h tests/vettori/vocediretta.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_voice_direct.cpp
build/test_voice_std: tests/test_voice_std.cpp src/voice_std.h src/voice_direct.h tests/vettori/vocestandard.txt
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_voice_std.cpp
build/test_voice_repeater: tests/test_voice_repeater.cpp tests/sim_voice_world.h src/voice_repeater.h src/voice_std.h src/voice_direct.h src/mesh_group.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_voice_repeater.cpp
build/test_node_window: tests/test_node_window.cpp src/node_window.h src/mesh_group.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_window.cpp
build/test_abort_mittente: tests/test_abort_mittente.cpp tests/sim_world.h src/medium.h src/img_proto.h src/frames.h src/chip_limits.h src/estimate.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_abort_mittente.cpp

build/test_pos_beacon: tests/test_pos_beacon.cpp src/pos_beacon.h src/position.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_pos_beacon.cpp
build/test_pos_uplink: tests/test_pos_uplink.cpp src/pos_uplink.h src/refl_client.h src/mesh_group.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_pos_uplink.cpp
build/test_position_text: tests/test_position_text.cpp src/position_text.h src/position.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_position_text.cpp

build/test_loop_stat: tests/test_loop_stat.cpp src/loop_stat.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_loop_stat.cpp

build/test_photo_trim: tests/test_photo_trim.cpp src/photo_trim.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_photo_trim.cpp

build/test_mobile_wake: tests/test_mobile_wake.cpp src/mobile_wake.h src/mesh_group.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_mobile_wake.cpp

build/test_rest_sim: tests/test_rest_sim.cpp src/node_rest.h src/mobile_wake.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_rest_sim.cpp

build/test_node_rest: tests/test_node_rest.cpp src/node_rest.h
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_node_rest.cpp

build/test_voce_r10: tests/test_voce_r10.cpp src/frames.h src/estimate.h src/img_proto.h src/medium.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_voce_r10.cpp
build/test_node_responder: tests/test_node_responder.cpp src/node_responder.h src/data_request.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_responder.cpp
build/test_node_store: tests/test_node_store.cpp src/node_store.h src/data_request.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_store.cpp
build/test_node_shell: tests/test_node_shell.cpp src/node_shell.h src/node_store.h src/node_responder.h src/data_request.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_shell.cpp
build/test_node_selftest: tests/test_node_selftest.cpp src/node_selftest.h src/node_shell.h src/node_store.h src/node_responder.h src/data_request.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_selftest.cpp
build/test_node_v2text: tests/test_node_v2text.cpp src/node_v2text.h src/data_request.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_v2text.cpp
build/test_node_data: tests/test_node_data.cpp src/node_data.h src/node_shell.h src/medium.h tests/sim_world.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_data.cpp
build/test_msg_relay: tests/test_msg_relay.cpp src/msg_engine.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_msg_relay.cpp
build/test_nodi_msg: tests/test_nodi_msg.cpp src/msg_engine.h src/node_list.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_nodi_msg.cpp
build/test_node_list: tests/test_node_list.cpp src/node_list.h src/refl_client.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_list.cpp
build/test_node_radio: tests/test_node_radio.cpp tests/sim_voice_world.h src/voice_repeater.h src/voice_std.h src/node_radio.h src/node_data.h src/node_shell.h src/node_v2text.h src/medium.h tests/sim_world.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_radio.cpp
build/test_node_display: tests/test_node_display.cpp src/node_display.h src/display_model.h src/node_shell.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_display.cpp
build/test_node_sysop: tests/test_node_sysop.cpp src/node_sysop.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_node_sysop.cpp
build/test_nodo_web: tests/test_nodo_web.cpp src/nodo_web.h src/position_text.h src/node_shell.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -o $@ tests/test_nodo_web.cpp
build/test_wifi_retry: tests/test_wifi_retry.cpp src/wifi_retry.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_wifi_retry.cpp
build/test_rx_quality: tests/test_rx_quality.cpp src/rx_quality.h lib/voicecore/quality_report.cpp
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I lib/voicecore -o $@ tests/test_rx_quality.cpp
build/test_ota_fetch: tests/test_ota_fetch.cpp src/ota_fetch.h src/ota_stage.h src/ota_image.h src/sha256_stream.h lib/voicecore/sha256.cpp
	@mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I src -o $@ tests/test_ota_fetch.cpp

build/test_ota: tests/test_ota.cpp src/ota_image.h src/ota_stage.h src/ota_boot.h src/sha256_stream.h tests/vettori/ota.txt lib/voicecore/sha256.cpp
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I src -o $@ tests/test_ota.cpp
build/test_data_dialog: tests/test_data_dialog.cpp src/data_dialog.h src/data_request.h src/node_responder.h tests/testing.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -I tests -I src -o $@ tests/test_data_dialog.cpp
build/test_protocol: tests/test_protocol.cpp src/img_proto.h src/frames.h src/chip_limits.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_protocol.cpp
build/test_limits: tests/test_limits.cpp src/chip_limits.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_limits.cpp
build/test_frames: tests/test_frames.cpp src/frames.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_frames.cpp
build/test_conformance: tests/test_conformance.cpp src/ble_bridge.h src/estimate.h
	mkdir -p build
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -o $@ tests/test_conformance.cpp
clean:
	rm -rf build
.PHONY: test clean

# Il disegno dell'OLED contro la libreria VERA Adafruit_GFX 2.0.0 (la stessa di platformio.ini), scaricata da GitHub (serve la rete). Senza rete la prova si salta e lo dice.
GFX_VERSION = 2.0.0
build/gfx/src/Adafruit_GFX.cpp:
	mkdir -p build
	-git clone -q --depth 1 --branch $(GFX_VERSION) https://github.com/adafruit/Adafruit-GFX-Library build/gfx
build/gfx.o: build/gfx/src/Adafruit_GFX.cpp
	$(CXX) -std=c++17 -w -O1 -DARDUINO=100 -Itests/arduino_stub -Ibuild/gfx/src -c -o $@ build/gfx/src/Adafruit_GFX.cpp
build/test_oled_real: tests/test_oled_real.cpp src/display_draw.h src/display_model.h build/gfx.o tests/testing.h
	$(CXX) -std=c++17 -Wall -Wextra -O1 -g -fsanitize=address,undefined -DARDUINO=100 -Itests/arduino_stub -Ibuild/gfx/src -I tests -o $@ tests/test_oled_real.cpp build/gfx.o
oled-real:
	-$(MAKE) -s build/gfx/src/Adafruit_GFX.cpp
	@if [ -f build/gfx/src/Adafruit_GFX.cpp ]; then $(MAKE) -s build/test_oled_real && ./build/test_oled_real; else echo "test_oled_real SALTATA: libreria Adafruit_GFX $(GFX_VERSION) non scaricabile (serve la rete)"; fi
.PHONY: oled-real

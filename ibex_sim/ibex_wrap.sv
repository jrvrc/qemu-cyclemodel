// Copyright lowRISC contributors.
// Licensed under the Apache License, Version 2.0, see LICENSES/Apache-2.0.txt for details.
// SPDX-License-Identifier: Apache-2.0
//
// Adapted from examples/simple_system/rtl/ibex_simple_system.sv of the Ibex project
// (https://github.com/lowRISC/ibex, see NOTICE): the tie-offs of the unused ports of ibex_top
// are taken from there. Modified for this repository: reduced to the instruction and data
// memory interfaces, parameterised multiplier / branch target ALU / writeback stage.
// Thin wrapper around ibex_top that exposes only the instruction and data
// memory interfaces, for a C++ memory model (tb_ibex.cpp). Configuration is
// selected with -G parameters; the defaults match the 'small' configuration of
// ibex_configs.yaml (2-stage pipeline, no branch target ALU, fast multi-cycle
// multiplier).
module ibex_wrap #(
  parameter int unsigned RV32M_SEL        = 2,   // 0 none, 1 slow, 2 fast, 3 single cycle
  parameter bit          BranchTargetALU  = 1'b0,
  parameter bit          WritebackStage   = 1'b0
) (
  input  logic        clk_i,
  input  logic        rst_ni,
  input  logic [31:0] boot_addr_i,

  output logic        instr_req_o,
  input  logic        instr_gnt_i,
  input  logic        instr_rvalid_i,
  output logic [31:0] instr_addr_o,
  input  logic [31:0] instr_rdata_i,

  output logic        data_req_o,
  input  logic        data_gnt_i,
  input  logic        data_rvalid_i,
  output logic        data_we_o,
  output logic [3:0]  data_be_o,
  output logic [31:0] data_addr_o,
  output logic [31:0] data_wdata_o,
  input  logic [31:0] data_rdata_i
);
  import ibex_pkg::*;

  ibex_top #(
    .BaseIsa         ( ibex_pkg::BaseIsaRV32I        ),
    .RV32E           ( 1'b0                          ),
    .RV32M           ( ibex_pkg::rv32m_e'(RV32M_SEL) ),
    .RV32B           ( ibex_pkg::RV32BNone           ),
    .RV32ZC          ( ibex_pkg::RV32Zca             ),
    .RegFile         ( ibex_pkg::RegFileFF           ),
    .BranchTargetALU ( BranchTargetALU               ),
    .WritebackStage  ( WritebackStage                ),
    .ICache          ( 1'b0                          ),
    .BranchPredictor ( 1'b0                          ),
    .DbgTriggerEn    ( 1'b0                          ),
    .SecureIbex      ( 1'b0                          ),
    .PMPEnable       ( 1'b0                          ),
    .MHPMCounterNum  ( 0                             ),
    .DmBaseAddr      ( 32'h00100000                  ),
    .DmAddrMask      ( 32'h00000003                  ),
    .DmHaltAddr      ( 32'h00100000                  ),
    .DmExceptionAddr ( 32'h00100000                  )
  ) u_top (
    .clk_i                     (clk_i),
    .rst_ni                    (rst_ni),
    .test_en_i                 (1'b0),
    .scan_rst_ni               (1'b1),
    .ram_cfg_icache_tag_i      ('{default: prim_ram_1p_pkg::RAM_1P_CFG_REQ_DEFAULT}),
    .ram_cfg_icache_tag_o      (),
    .ram_cfg_icache_data_i     ('{default: prim_ram_1p_pkg::RAM_1P_CFG_REQ_DEFAULT}),
    .ram_cfg_icache_data_o     (),
    .hart_id_i                 (32'b0),
    .boot_addr_i               (boot_addr_i),
    .trvk_heap_base_addr_i     (32'h00000000),

    .instr_req_o               (instr_req_o),
    .instr_gnt_i               (instr_gnt_i),
    .instr_rvalid_i            (instr_rvalid_i),
    .instr_addr_o              (instr_addr_o),
    .instr_rdata_i             (instr_rdata_i),
    .instr_rdata_intg_i        ('0),
    .instr_err_i               (1'b0),

    .data_req_o                (data_req_o),
    .data_gnt_i                (data_gnt_i),
    .data_rvalid_i             (data_rvalid_i),
    .data_we_o                 (data_we_o),
    .data_be_o                 (data_be_o),
    .data_addr_o               (data_addr_o),
    .data_wdata_o              (data_wdata_o),
    .data_wdata_intg_o         (),
    .data_tag_o                (),
    .data_rdata_i              (data_rdata_i),
    .data_rdata_intg_i         ('0),
    .data_tag_i                (ibex_pkg::IbexMuBiOff),
    .data_err_i                (1'b0),

    .trvk_revbm_req_o          (),
    .trvk_revbm_gnt_i          (1'b0),
    .trvk_revbm_rvalid_i       (1'b0),
    .trvk_revbm_addr_o         (),
    .trvk_revbm_rdata_i        ('0),
    .trvk_revbm_rdata_intg_i   ('0),
    .trvk_revbm_err_i          (1'b0),

    .irq_software_i            (1'b0),
    .irq_timer_i               (1'b0),
    .irq_external_i            (1'b0),
    .irq_fast_i                (15'b0),
    .irq_nm_i                  (1'b0),

    .scramble_key_valid_i      ('0),
    .scramble_key_i            ('0),
    .scramble_nonce_i          ('0),
    .scramble_req_o            (),

    .debug_req_i               (1'b0),
    .crash_dump_o              (),
    .double_fault_seen_o       (),

    .fetch_enable_i            (ibex_pkg::IbexMuBiOn),
    .mcounteren_writable_i     (ibex_pkg::IbexMuBiOn),
    .alert_minor_o             (),
    .alert_major_internal_o    (),
    .alert_major_bus_o         (),
    .core_sleep_o              (),

    .lockstep_cmp_en_o         (),
    .data_req_shadow_o         (),
    .data_we_shadow_o          (),
    .data_be_shadow_o          (),
    .data_addr_shadow_o        (),
    .data_wdata_shadow_o       (),
    .data_wdata_intg_shadow_o  (),
    .instr_req_shadow_o        (),
    .instr_addr_shadow_o       (),
    .trvk_revbm_req_shadow_o   (),
    .trvk_revbm_addr_shadow_o  (),

    .cheriot_enable_i          (ibex_pkg::IbexMuBiOff),
    .cheriot_enable_shadow_i   (ibex_pkg::IbexMuBiOff),
    .cheriot_enable_cmp_i      (ibex_pkg::IbexMuBiOff)
  );
endmodule

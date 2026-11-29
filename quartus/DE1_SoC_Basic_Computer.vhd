library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity DE1_SoC_Basic_Computer is
    port (
        CLOCK_50   : in    std_logic;
        KEY        : in    std_logic_vector(3 downto 0);
        SW         : in    std_logic_vector(9 downto 0);

        LEDR       : out   std_logic_vector(9 downto 0);

        HEX0       : out   std_logic_vector(6 downto 0);
        HEX1       : out   std_logic_vector(6 downto 0);
        HEX2       : out   std_logic_vector(6 downto 0);
        HEX3       : out   std_logic_vector(6 downto 0);
        HEX4       : out   std_logic_vector(6 downto 0);
        HEX5       : out   std_logic_vector(6 downto 0);

        GPIO_0     : inout std_logic_vector(35 downto 0);
        GPIO_1     : inout std_logic_vector(35 downto 0);

        DRAM_DQ    : inout std_logic_vector(15 downto 0);
        DRAM_ADDR  : out   std_logic_vector(12 downto 0);
        DRAM_BA    : out   std_logic_vector(1 downto 0);
        DRAM_CAS_N : out   std_logic;
        DRAM_RAS_N : out   std_logic;
        DRAM_CLK   : out   std_logic;
        DRAM_CKE   : out   std_logic;
        DRAM_CS_N  : out   std_logic;
        DRAM_WE_N  : out   std_logic;
        DRAM_UDQM  : out   std_logic;
        DRAM_LDQM  : out   std_logic
    );
end DE1_SoC_Basic_Computer;

architecture rtl of DE1_SoC_Basic_Computer is

    component nios_system is
        port (
            clk                         : in    std_logic;
            reset_n                     : in    std_logic;
            ledr_export                 : out   std_logic_vector(9 downto 0);
            zs_addr_from_the_sdram      : out   std_logic_vector(12 downto 0);
            zs_ba_from_the_sdram        : out   std_logic_vector(1 downto 0);
            zs_cas_n_from_the_sdram     : out   std_logic;
            zs_cke_from_the_sdram       : out   std_logic;
            zs_cs_n_from_the_sdram      : out   std_logic;
            zs_dq_to_and_from_the_sdram : inout std_logic_vector(15 downto 0);
            zs_dqm_from_the_sdram       : out   std_logic_vector(1 downto 0);
            zs_ras_n_from_the_sdram     : out   std_logic;
            zs_we_n_from_the_sdram      : out   std_logic;
            switches_export             : in    std_logic_vector(9 downto 0);
            uart_pio_in_port            : in    std_logic_vector(1 downto 0);
            uart_pio_out_port           : out   std_logic_vector(1 downto 0)
        );
    end component;

    component sdram_pll is
        port (
            inclk0 : in  std_logic;
            c0     : out std_logic;
            c1     : out std_logic
        );
    end component;

    signal system_clock : std_logic;
    signal dram_ba_s    : std_logic_vector(1 downto 0);
    signal dram_dqm_s   : std_logic_vector(1 downto 0);

    -- UART_PIO ports: bit 0 = TX / RX, bit 1 = RTS_n / CTS_n
    signal uart_pio_out : std_logic_vector(1 downto 0);
    signal uart_pio_in  : std_logic_vector(1 downto 0);

begin

    SDRAM_PLL_INST : sdram_pll
        port map (
            inclk0 => CLOCK_50,
            c0     => DRAM_CLK,
            c1     => system_clock
        );

    NiosII : nios_system
        port map (
            clk                         => system_clock,
            reset_n                     => KEY(0),

            zs_addr_from_the_sdram      => DRAM_ADDR,
            zs_ba_from_the_sdram        => dram_ba_s,
            zs_cas_n_from_the_sdram     => DRAM_CAS_N,
            zs_cke_from_the_sdram       => DRAM_CKE,
            zs_cs_n_from_the_sdram      => DRAM_CS_N,
            zs_dq_to_and_from_the_sdram => DRAM_DQ,
            zs_dqm_from_the_sdram       => dram_dqm_s,
            zs_ras_n_from_the_sdram     => DRAM_RAS_N,
            zs_we_n_from_the_sdram      => DRAM_WE_N,
            ledr_export                 => LEDR,
            switches_export             => SW,
            uart_pio_in_port            => uart_pio_in,
            uart_pio_out_port           => uart_pio_out
        );

    DRAM_BA   <= dram_ba_s;
    DRAM_UDQM <= dram_dqm_s(1);
    DRAM_LDQM <= dram_dqm_s(0);

    -- Seven-segment displays off (active low)
    HEX0 <= (others => '1');
    HEX1 <= (others => '1');
    HEX2 <= (others => '1');
    HEX3 <= (others => '1');
    HEX4 <= (others => '1');
    HEX5 <= (others => '1');

    -- Internal loopback: TX drives RX and RTS_n drives CTS_n
    uart_pio_in <= uart_pio_out;

end rtl;

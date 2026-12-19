                                                                       
                                  
import pytest
from pytest_embedded import Dut
from pytest_embedded_idf.utils import idf_parametrize


@pytest.mark.generic
@idf_parametrize('target', ['esp32', 'esp32c3'], indirect=['target'])
def test_esp_hid(dut: Dut) -> None:
    dut.run_all_single_board_cases()

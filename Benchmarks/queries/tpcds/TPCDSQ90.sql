SELECT CAST(amc AS DECIMAL(15, 4)) / CAST(pmc AS DECIMAL(15, 4)) am_pm_ratio
FROM (SELECT COUNT(*) amc
       FROM tpcds_web_sales,
              tpcds_household_demographics,
              tpcds_time_dim,
              tpcds_web_page
       WHERE  ws_sold_time_sk =  tpcds_time_dim.t_time_sk
              AND ws_ship_hdemo_sk =  tpcds_household_demographics.hd_demo_sk
              AND ws_web_page_sk =  tpcds_web_page.wp_web_page_sk
              AND tpcds_time_dim.t_hour BETWEEN 12 AND 12 + 1
              AND tpcds_household_demographics.hd_dep_count = 8
              AND tpcds_web_page.wp_char_count BETWEEN 5000 AND 5200) at1,
       (SELECT COUNT(*) pmc
       FROM tpcds_web_sales,
              tpcds_household_demographics,
              tpcds_time_dim,
              tpcds_web_page
       WHERE  ws_sold_time_sk =  tpcds_time_dim.t_time_sk
              AND ws_ship_hdemo_sk =  tpcds_household_demographics.hd_demo_sk
              AND ws_web_page_sk =  tpcds_web_page.wp_web_page_sk
              AND tpcds_time_dim.t_hour BETWEEN 20 AND 20 + 1
              AND tpcds_household_demographics.hd_dep_count = 8
              AND tpcds_web_page.wp_char_count BETWEEN 5000 AND 5200) pt
ORDER BY am_pm_ratio
LIMIT 100
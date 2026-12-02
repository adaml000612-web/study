-- MySQL8.4.11 隔离实验；按编号顺序、按标注账号分别执行。class_123为题设临时实验口令。
-- a01 准备 导入后核对 | 登录账号 root
USE studentsdb;
SELECT VERSION() AS version, CURRENT_USER() AS account; SELECT 'student_info' AS object_name,COUNT(*) AS rows_count FROM student_info UNION ALL SELECT 'curriculum',COUNT(*) FROM curriculum UNION ALL SELECT 'grade',COUNT(*) FROM grade;

-- d01 1-1 更新前定位英语低分 | 登录账号 root
USE studentsdb;
SELECT g.s_id,c.c_name,g.score FROM grade g JOIN curriculum c ON g.c_id=c.c_id WHERE c.c_name='english' AND g.score<80;

-- d02 1-1 执行有条件更新并核对 | 登录账号 root
USE studentsdb;
UPDATE grade SET score=LEAST(score+5,85) WHERE c_id IN(SELECT c_id FROM curriculum WHERE c_name='english') AND score<80; SELECT ROW_COUNT() AS changed_rows; SELECT s_id,c_id,score FROM grade WHERE c_id='0004' ORDER BY s_id;

-- d03 1-2 批量插入归档表 | 登录账号 root
USE studentsdb;
CREATE TABLE grade_archive LIKE grade; INSERT INTO grade_archive(s_id,c_id,score) SELECT s_id,c_id,score FROM grade WHERE score>=85; SELECT ROW_COUNT() AS inserted_rows; SELECT * FROM grade_archive ORDER BY s_id,c_id;

-- d04 1-3 副本与更新前记录 | 登录账号 root
USE studentsdb;
CREATE TABLE grade_copy LIKE grade; INSERT INTO grade_copy SELECT * FROM grade; SELECT s_id,c_id,score FROM grade WHERE c_id IN(SELECT c_id FROM grade_copy WHERE s_id='0001') AND score<75 ORDER BY s_id,c_id;

-- d05 1-3 基于副本子查询更新 | 登录账号 root
USE studentsdb;
UPDATE grade SET score=score+3 WHERE c_id IN(SELECT c_id FROM grade_copy WHERE s_id='0001') AND score<75; SELECT ROW_COUNT() AS changed_rows; SELECT * FROM grade WHERE s_id='0002' ORDER BY c_id;

-- d06 1-4 分别清空与删除 | 登录账号 root
USE studentsdb;
TRUNCATE TABLE grade_archive; DROP TABLE grade_copy; SELECT COUNT(*) AS archive_rows FROM grade_archive; SHOW TABLES LIKE 'grade_copy'; DESC grade_archive;

-- i01 2-1 自动索引与表结构 | 登录账号 root
USE studentsdb;
SHOW INDEX FROM student_info; DESC student_info; SHOW INDEX FROM curriculum; DESC curriculum; SHOW INDEX FROM grade; DESC grade;

-- i02 2-2 删除三个主键索引 | 登录账号 root
USE studentsdb;
ALTER TABLE student_info DROP PRIMARY KEY; ALTER TABLE grade DROP PRIMARY KEY; ALTER TABLE curriculum DROP PRIMARY KEY; SHOW INDEX FROM student_info; SHOW INDEX FROM curriculum; SHOW INDEX FROM grade;

-- i03 2-2 建立指定的三类索引 | 登录账号 root
USE studentsdb;
CREATE UNIQUE INDEX cno_idx ON curriculum(c_id); CREATE INDEX grade_idx ON grade(score); CREATE UNIQUE INDEX grade_sid_cid_idx ON grade(s_id,c_id); SHOW INDEX FROM curriculum; SHOW INDEX FROM grade;

-- i04 2-2 查看并删除普通索引 | 登录账号 root
USE studentsdb;
SHOW INDEX FROM student_info; SHOW INDEX FROM grade; DROP INDEX grade_idx ON grade; SHOW INDEX FROM grade;

-- i05 索引探索 独立测试表及全扫描 | 登录账号 root
USE studentsdb;
CREATE TABLE grade_perf(s_id CHAR(4),c_id CHAR(4),score INT); SET SESSION cte_max_recursion_depth=2100; INSERT INTO grade_perf WITH RECURSIVE seq(n) AS (SELECT 1 UNION ALL SELECT n+1 FROM seq WHERE n<2000) SELECT LPAD(n,4,'0'),LPAD(c.c,4,'0'),60+MOD(n+c.c,41) FROM seq CROSS JOIN (SELECT 1 c UNION ALL SELECT 2 UNION ALL SELECT 3 UNION ALL SELECT 4 UNION ALL SELECT 5)c; SELECT COUNT(*) AS test_rows FROM grade_perf; EXPLAIN SELECT * FROM grade_perf WHERE s_id='1500' AND score>=80;

-- i06 索引探索 复合索引及失效场景 | 登录账号 root
USE studentsdb;
CREATE INDEX sid_score_idx ON grade_perf(s_id,score); ANALYZE TABLE grade_perf; EXPLAIN SELECT * FROM grade_perf WHERE s_id='1500' AND score>=80; EXPLAIN SELECT * FROM grade_perf WHERE SUBSTRING(s_id,1,4)='1500' AND score>=80; SELECT * FROM grade_perf WHERE s_id='1500' AND score>=80;

-- v01 3-1 学生成绩安全视图 | 登录账号 root
USE studentsdb;
CREATE SQL SECURITY DEFINER VIEW v_stu_score AS SELECT s.s_id,s.s_name,c.c_name,g.score FROM student_info s JOIN grade g ON s.s_id=g.s_id JOIN curriculum c ON g.c_id=c.c_id; SELECT * FROM v_stu_score ORDER BY s_id,c_name; DESC v_stu_score;

-- v02 3-2 聚合视图和派生视图 | 登录账号 root
USE studentsdb;
CREATE VIEW v_course_avg AS SELECT c.c_id,c.c_name,AVG(g.score) AS avg_score,CASE WHEN AVG(g.score)>=90 THEN '优秀' WHEN AVG(g.score)>=80 THEN '良好' ELSE '需关注' END AS level_name FROM curriculum c LEFT JOIN grade g ON c.c_id=g.c_id GROUP BY c.c_id,c.c_name; CREATE VIEW v_low_avg_course AS SELECT * FROM v_course_avg WHERE avg_score<80; SELECT c_id,c_name,ROUND(avg_score,2) AS avg_score,level_name FROM v_course_avg ORDER BY c_id; SELECT * FROM v_low_avg_course ORDER BY c_id;

-- v03 3-3 女学生视图及边界 | 登录账号 root
USE studentsdb;
CREATE VIEW v_female_stu AS SELECT s_id,s_name,s_sex,birthdate,address FROM student_info WHERE s_sex='female' WITH CASCADED CHECK OPTION; SELECT * FROM v_female_stu ORDER BY s_id;

-- v04 3-3 通过女性视图插入男性 | 登录账号 root
USE studentsdb;
INSERT INTO v_female_stu VALUES('9001','LabMale','male','2000-01-01','Test');

-- v05 3-4 连接视图INSERT验证 | 登录账号 root
USE studentsdb;
INSERT INTO v_stu_score(s_id,s_name,c_name,score) VALUES('9002','JoinNew','english',88);

-- v06 3-4 连接视图UPDATE验证 | 登录账号 root
USE studentsdb;
START TRANSACTION; UPDATE v_stu_score SET score=score+1 WHERE s_id='0001' AND c_name='english'; SELECT ROW_COUNT() AS changed_rows; SELECT * FROM v_stu_score WHERE s_id='0001' AND c_name='english'; ROLLBACK;

-- v07 3-4 连接视图DELETE验证 | 登录账号 root
USE studentsdb;
DELETE FROM v_stu_score WHERE s_id='0001';

-- v08 3-4 聚合视图INSERT验证 | 登录账号 root
USE studentsdb;
INSERT INTO v_course_avg(c_id,c_name,avg_score) VALUES('9003','Test',88);

-- v09 3-4 聚合视图UPDATE验证 | 登录账号 root
USE studentsdb;
UPDATE v_course_avg SET avg_score=90 WHERE c_id='0001';

-- v10 3-4 聚合视图DELETE验证 | 登录账号 root
USE studentsdb;
DELETE FROM v_course_avg WHERE c_id='0001';

-- v11 3-4 单表视图三种操作验证 | 登录账号 root
USE studentsdb;
START TRANSACTION; INSERT INTO v_female_stu VALUES('9004','LabGirl','female','2000-01-01','Test'); SELECT ROW_COUNT() AS inserted_rows; UPDATE v_female_stu SET address='NewTest' WHERE s_id='9004'; SELECT ROW_COUNT() AS updated_rows; SELECT * FROM v_female_stu WHERE s_id='9004'; DELETE FROM v_female_stu WHERE s_id='9004'; SELECT ROW_COUNT() AS deleted_rows; ROLLBACK;

-- v12 3-5 修改视图并导出定义 | 登录账号 root
USE studentsdb;
CREATE OR REPLACE SQL SECURITY DEFINER VIEW v_stu_score AS SELECT s.s_id,s.s_name,s.s_sex,c.c_name,g.score FROM student_info s JOIN grade g ON s.s_id=g.s_id JOIN curriculum c ON g.c_id=c.c_id; DESC v_stu_score; SHOW CREATE VIEW v_stu_score; SHOW CREATE VIEW v_course_avg; SHOW CREATE VIEW v_low_avg_course; SHOW CREATE VIEW v_female_stu;

-- v13 3-5 普通DROP不自动级联 | 登录账号 root
USE studentsdb;
DROP VIEW v_course_avg; SHOW FULL TABLES WHERE Table_type='VIEW';

-- v14 3-5 查询失效的依赖视图 | 登录账号 root
USE studentsdb;
SELECT * FROM v_low_avg_course;

-- v15 3-5 CASCADE在MySQL中的实际语义 | 登录账号 root
USE studentsdb;
CREATE VIEW v_course_avg AS SELECT c.c_id,c.c_name,AVG(g.score) AS avg_score,CASE WHEN AVG(g.score)>=90 THEN '优秀' WHEN AVG(g.score)>=80 THEN '良好' ELSE '需关注' END AS level_name FROM curriculum c LEFT JOIN grade g ON c.c_id=g.c_id GROUP BY c.c_id,c.c_name; DROP VIEW v_course_avg CASCADE; SHOW FULL TABLES LIKE 'v_low_avg_course';

-- v16 3-5 恢复依赖和基表删除演示 | 登录账号 root
USE studentsdb;
CREATE VIEW v_course_avg AS SELECT c.c_id,c.c_name,AVG(g.score) AS avg_score,CASE WHEN AVG(g.score)>=90 THEN '优秀' WHEN AVG(g.score)>=80 THEN '良好' ELSE '需关注' END AS level_name FROM curriculum c LEFT JOIN grade g ON c.c_id=g.c_id GROUP BY c.c_id,c.c_name; SELECT * FROM v_low_avg_course; CREATE TABLE view_base_demo(id INT); CREATE VIEW view_dep_demo AS SELECT * FROM view_base_demo; DROP TABLE view_base_demo; SHOW FULL TABLES LIKE 'view_dep_demo';

-- v17 3-6 删除基表后查询依赖视图 | 登录账号 root
USE studentsdb;
SELECT * FROM view_dep_demo;

-- s01 4-1 创建四个本地实验用户 | 登录账号 root
USE studentsdb;
DROP VIEW view_dep_demo; DROP TABLE grade_perf; CREATE USER 'teacher'@'localhost' IDENTIFIED BY 'class_123'; CREATE USER 'counselor'@'localhost' IDENTIFIED BY 'class_123'; CREATE USER 'admin_user'@'localhost' IDENTIFIED BY 'class_123'; CREATE USER 'intern'@'localhost' IDENTIFIED BY 'class_123'; SELECT User,Host,plugin FROM mysql.user WHERE User IN('teacher','counselor','admin_user','intern') ORDER BY User;

-- s02 4-2 建立角色和分级授权 | 登录账号 root
USE studentsdb;
CREATE ROLE 'r_teacher','r_counselor','r_admin','r_intern'; GRANT SELECT(s_id,s_name),UPDATE(address) ON studentsdb.student_info TO 'r_teacher'; GRANT SELECT(s_id,c_id,score),UPDATE ON studentsdb.grade TO 'r_teacher'; GRANT SELECT ON studentsdb.v_stu_score TO 'r_teacher','r_counselor'; GRANT SELECT,INSERT,UPDATE,DELETE,CREATE,DROP ON studentsdb.* TO 'r_admin'; GRANT SELECT(c_name) ON studentsdb.curriculum TO 'r_intern'; GRANT 'r_teacher' TO 'teacher'@'localhost'; GRANT 'r_counselor' TO 'counselor'@'localhost'; GRANT 'r_admin' TO 'admin_user'@'localhost'; GRANT 'r_intern' TO 'intern'@'localhost'; SET DEFAULT ROLE ALL TO 'teacher'@'localhost','counselor'@'localhost','admin_user'@'localhost','intern'@'localhost'; SHOW GRANTS FOR 'teacher'@'localhost' USING 'r_teacher'; SHOW GRANTS FOR 'counselor'@'localhost' USING 'r_counselor'; SHOW GRANTS FOR 'admin_user'@'localhost' USING 'r_admin'; SHOW GRANTS FOR 'intern'@'localhost' USING 'r_intern';

-- s03 4-2 查看权限数据字典 | 登录账号 root
USE studentsdb;
SELECT Host,Db,User,Table_name,Column_name,Column_priv FROM mysql.columns_priv WHERE Db='studentsdb' ORDER BY User,Table_name,Column_name; SELECT User,Db,Table_name,Table_priv FROM mysql.tables_priv WHERE Db='studentsdb' ORDER BY User,Table_name; SELECT User,Db,Select_priv,Insert_priv,Update_priv,Delete_priv,Create_priv,Drop_priv,Grant_priv FROM mysql.db WHERE User='r_admin'; SELECT FROM_USER,TO_USER FROM mysql.role_edges ORDER BY TO_USER;

-- s04 teacher 正向查看允许字段 | 登录账号 teacher
USE studentsdb;
SELECT CURRENT_USER(),CURRENT_ROLE(); SELECT s_id,s_name FROM student_info; SELECT * FROM v_stu_score LIMIT 3;

-- s05 4-4 teacher 禁止查看地址 | 登录账号 teacher
USE studentsdb;
SELECT s_name,address FROM student_info;

-- s06 4-4 teacher 更新成绩 | 登录账号 teacher
USE studentsdb;
UPDATE grade SET score=score WHERE s_id='0001'; SELECT ROW_COUNT() AS changed_rows;

-- s07 teacher 禁止删除学生 | 登录账号 teacher
USE studentsdb;
DELETE FROM student_info WHERE s_id='0001';

-- s08 teacher 更新地址字段验证 | 登录账号 teacher
USE studentsdb;
START TRANSACTION; UPDATE student_info SET address='LabTest' WHERE s_id='0001'; SELECT ROW_COUNT() AS changed_rows; ROLLBACK;

-- s09 4-4 counselor 只能读视图 | 登录账号 counselor
USE studentsdb;
SELECT CURRENT_USER(),CURRENT_ROLE(); SELECT * FROM v_stu_score LIMIT 5;

-- s10 4-4 counselor 禁止访问基表 | 登录账号 counselor
USE studentsdb;
SELECT * FROM student_info;

-- s11 4-4 admin_user 数据库内建删读写 | 登录账号 admin_user
USE studentsdb;
SELECT CURRENT_USER(),CURRENT_ROLE(); CREATE TABLE temp_check(id INT); INSERT INTO temp_check VALUES(1); SELECT * FROM temp_check; UPDATE temp_check SET id=2; DELETE FROM temp_check WHERE id=2; DROP TABLE temp_check; SHOW GRANTS;

-- s12 admin_user 禁止读取系统账号表 | 登录账号 admin_user
USE studentsdb;
SELECT User,Host FROM mysql.user;

-- s13 intern 只能查看课程名称 | 登录账号 intern
USE studentsdb;
SELECT CURRENT_USER(),CURRENT_ROLE(); SELECT c_name FROM curriculum;

-- s14 intern 禁止读取课程全字段 | 登录账号 intern
USE studentsdb;
SELECT * FROM curriculum;

-- s15 4-4 intern 禁止修改成绩 | 登录账号 intern
USE studentsdb;
UPDATE grade SET score=0;

-- s16 4-5 创建friend并先检查转授权 | 登录账号 root
USE studentsdb;
CREATE USER 'friend'@'localhost' IDENTIFIED BY 'class_123'; SHOW GRANTS FOR 'intern'@'localhost' USING 'r_intern';

-- s17 intern 无转授权权限的失败证据 | 登录账号 intern
USE studentsdb;
GRANT SELECT(c_name) ON studentsdb.curriculum TO 'friend'@'localhost';

-- s18 4-5 撤销教师成绩更新 | 登录账号 root
USE studentsdb;
REVOKE UPDATE ON studentsdb.grade FROM 'r_teacher'; SHOW GRANTS FOR 'teacher'@'localhost' USING 'r_teacher';

-- s19 4-5 teacher 重新连接验证撤权 | 登录账号 teacher
USE studentsdb;
UPDATE grade SET score=score WHERE s_id='0001';

-- s20 4-5 授予学生转授权能力 | 登录账号 root
USE studentsdb;
GRANT SELECT(c_name) ON studentsdb.curriculum TO 'intern'@'localhost' WITH GRANT OPTION; SHOW GRANTS FOR 'intern'@'localhost'; SELECT User,Table_name,Table_priv FROM mysql.tables_priv WHERE User='intern'; SELECT User,Table_name,Column_name,Column_priv FROM mysql.columns_priv WHERE User='intern';

-- s21 4-5 intern 将课程查询权限转授friend | 登录账号 intern
USE studentsdb;
GRANT SELECT(c_name) ON studentsdb.curriculum TO 'friend'@'localhost'; SHOW GRANTS;

-- s22 friend 新连接验证收到的权限 | 登录账号 friend
USE studentsdb;
SELECT CURRENT_USER(); SELECT c_name FROM curriculum;

-- s23 安全收尾 收紧权限并查看残留授权 | 登录账号 root
USE studentsdb;
REVOKE GRANT OPTION ON studentsdb.curriculum FROM 'intern'@'localhost'; REVOKE SELECT(c_name) ON studentsdb.curriculum FROM 'intern'@'localhost'; SHOW GRANTS FOR 'friend'@'localhost'; REVOKE UPDATE(address) ON studentsdb.student_info FROM 'r_teacher'; SHOW GRANTS FOR 'teacher'@'localhost' USING 'r_teacher';

-- s24 4-5 撤销教师全部有效权限并删账号 | 登录账号 root
USE studentsdb;
REVOKE 'r_teacher' FROM 'teacher'@'localhost'; REVOKE ALL PRIVILEGES,GRANT OPTION FROM 'teacher'@'localhost'; SHOW GRANTS FOR 'teacher'@'localhost'; DROP USER 'teacher'@'localhost'; DROP ROLE 'r_teacher'; DROP USER 'friend'@'localhost'; SELECT User,Host FROM mysql.user WHERE User IN('teacher','friend');

-- s25 角色删除及最终数据核对 | 登录账号 root
USE studentsdb;
CREATE ROLE 'r_temp_demo'; DROP ROLE 'r_temp_demo'; SELECT 'students' AS object_name,COUNT(*) AS rows_count FROM student_info UNION ALL SELECT 'curriculum',COUNT(*) FROM curriculum UNION ALL SELECT 'grade',COUNT(*) FROM grade; SELECT * FROM grade WHERE s_id='0002' ORDER BY c_id; SELECT s_id,address FROM student_info WHERE s_id='0001'; SELECT User,Host FROM mysql.user WHERE User IN('teacher','friend','counselor','admin_user','intern') ORDER BY User;
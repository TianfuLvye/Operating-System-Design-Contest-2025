	.file	"init.c"
	.option pic
	.option norelax
	.text
	.section	.rodata.str1.8,"aMS",@progbits,1
	.align	3
.LC0:
	.string	"init: starting %s\n"
	.align	3
.LC1:
	.string	"init: fork failed\n"
	.align	3
.LC2:
	.string	"init: exec %s failed\n"
	.align	3
.LC3:
	.string	"init: wait returned an error\n"
	.section	.text.startup,"ax",@progbits
	.align	1
	.globl	main
	.type	main, @function
main:
	addi	sp,sp,-48
	li	a2,0
	li	a1,1
	li	a0,2
	sd	ra,40(sp)
	sd	s1,24(sp)
	sd	s3,8(sp)
	sd	s4,0(sp)
	sd	s0,32(sp)
	sd	s2,16(sp)
	call	dev@plt
	li	a0,0
	call	dup@plt
	li	a0,0
	call	dup@plt
	lla	s1,.LANCHOR0
	lla	s3,.LANCHOR0+40
	lla	s4,.LC0
.L5:
	ld	s2,0(s1)
	mv	a0,s4
	mv	a1,s2
	call	printf@plt
	call	fork@plt
	mv	s0,a0
	bge	a0,zero,.L2
	lla	a0,.LC1
.L11:
	call	printf@plt
	j	.L10
.L2:
	bne	a0,zero,.L3
	lla	a1,.LANCHOR1
	mv	a0,s2
	call	exec@plt
	mv	a1,s2
	lla	a0,.LC2
	call	printf@plt
.L10:
	li	a0,1
	call	exit@plt
.L3:
	li	a0,0
	call	wait@plt
	beq	s0,a0,.L4
	bge	a0,zero,.L3
	lla	a0,.LC3
	j	.L11
.L4:
	addi	s1,s1,8
	bne	s3,s1,.L5
	call	shutdown@plt
	ld	ra,40(sp)
	ld	s0,32(sp)
	ld	s1,24(sp)
	ld	s2,16(sp)
	ld	s3,8(sp)
	ld	s4,0(sp)
	li	a0,0
	addi	sp,sp,48
	jr	ra
	.size	main, .-main
	.section	.rodata.str1.8
	.align	3
.LC4:
	.string	"getcwd"
	.align	3
.LC5:
	.string	"write"
	.align	3
.LC6:
	.string	"getpid"
	.align	3
.LC7:
	.string	"times"
	.align	3
.LC8:
	.string	"uname"
	.globl	argv
	.align	3
.LC9:
	.string	"sh"
	.section	.data.rel.local,"aw"
	.align	3
	.set	.LANCHOR1,. + 0
	.type	argv, @object
	.size	argv, 16
argv:
	.dword	.LC9
	.dword	0
	.section	.data.rel.ro.local,"aw"
	.align	3
	.set	.LANCHOR0,. + 0
	.type	tests.0, @object
	.size	tests.0, 40
tests.0:
	.dword	.LC4
	.dword	.LC5
	.dword	.LC6
	.dword	.LC7
	.dword	.LC8
	.ident	"GCC: (Ubuntu 11.4.0-1ubuntu1~22.04) 11.4.0"
	.section	.note.GNU-stack,"",@progbits

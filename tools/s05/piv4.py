from handV import np, V, unit, smooth, L, Hand


def frame(d, b, sgn):
    z = unit(V(d))
    x = sgn * unit(np.cross(b, z))
    y = sgn * np.cross(z, x)
    return np.column_stack((x, y, z))


def choose(a, f, right, elbow=None, only=False):
    P = lambda i: a[i, :, 3] * 1e3
    R = lambda i: unit(a[i, :, :3].T).T
    k = 276 if right else 249
    W = P(k).copy()
    el = P(k - 7)
    H = R(1)
    B = R(0).T
    if right:
        reach = smooth((f - 542) / 46) * (1 - smooth((f - 736) / 56))
        W += H @ V([2, 4, 21]) * reach
        d = L(H.T @ R(k)[:, 2], [-0.36, -0.105, 0.925], reach)
        b = L(H.T @ R(k)[:, 1], [0.05, 0.99, 0.22], smooth((f - 541) / 12))
        ax = H @ frame(d, b, 1)
        bends = [[3, 8, 7], [6, 9, 6], [76, 80, 40], [80, 82, 37]]
        sp = [-1, -1, -4, -7]
        th = [-3, 13, 16, 5, 30]
        if f <= 604:
            th = [-5, 13, 16, 6, 30]
            bends[2:] = [[82, 85, 44], [85, 89, 38]]
    else:
        ax = B @ frame(
            [-0.16 if right else -0.13, 0.12, -1],
            [1, 0.45, 0.08] if right else [-0.71, 0.69, 0.06],
            1 if right else -1,
        )
        bends = [[2, 8, 7], [5, 11, 8], [11, 19, 10], [14, 26, 13]]
        sp = [7, 2, -3, -11]
        th = [6, 10, 8, 2, 30]
    hand = Hand(right).build(bends, sp, th)
    if right:
        target = P(1) + H @ [-4, 113, -16]
        W = L(W, target - ax @ hand.tips[1], reach)
    if only:
        return W, (hand, ax)
    return W, hand.world(W, ax, W - el if elbow is None else W - elbow)
